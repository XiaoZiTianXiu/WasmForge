// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "EditorSubsystem.h"
#include "ShaderAuditSession.h"

#include "ShaderAuditEditorSubsystem.generated.h"

class FShaderAuditSubsystemExtension;

DECLARE_MULTICAST_DELEGATE(FOnShaderSHKFileLoaded)
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnShaderAuditSessionLoaded, int32, SessionId);

/** Overview of one loaded Shader Audit session (one shader format of one build). */
USTRUCT(meta = (PythonType))
struct FShaderAuditSessionSummary
{
	GENERATED_BODY()

	/** Id used by every other Shader Audit call. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 SessionId = INDEX_NONE;

	/** Session name parsed from the SHK file name, usually the shader format (e.g. "PCD3D_SM6"). */
	UPROPERTY(meta = (PythonReadOnly))
	FString SessionName;

	/** The primary SHK file the session was loaded from. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Filename;

	/** Number of SHK rows, i.e. rows in the shader table. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumShkEntries = 0;

	/** Number of distinct compiled shaders (distinct output hashes). */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumUniqueShaders = 0;

	/** Number of distinct assets (materials, instances, Niagara scripts, global shaders...) that own shaders. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumMaterials = 0;

	/** True when at least one shader bytecode archive was imported, which fills the size columns of the shader table. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bHasBytecode = false;

	/** Number of .ushaderbytecode archives attached. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumBytecodeArchives = 0;
};

/**
 * Every SHK row of a session as parallel columns: element i of each array describes row i.
 * A row is one shader an asset needs (asset x shader type x vertex factory x permutation). Rows
 * with the same OutputHash share one compiled shader, so count distinct hashes, not rows, for
 * build cost. Columns convert straight to Python lists, e.g. pandas.DataFrame(table.to_dict()).
 */
USTRUCT(meta = (PythonType))
struct FShaderAuditShaderTable
{
	GENERATED_BODY()

	/** Object path of the asset as recorded by the cook (e.g. "/Game/Foo/MI_Bar.MI_Bar"). */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> MaterialPath;

	/** Class of the asset as recorded by the cook (e.g. "MaterialInstanceConstant", "GlobalShader"). */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FName> MaterialClass;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FName> ShaderType;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FName> VertexFactoryType;

	/** Shader stage (e.g. "SF_Pixel"). */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FName> Frequency;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FName> PermutationId;

	/** Output hash of the compiled shader, as hex. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> OutputHash;

	/**
	 * Number of distinct assets that use this row's compiled shader. The Shader Audit tab charges
	 * each asset 1 / RefCount per distinct hash it uses (or CompressedSize / RefCount with bytecode).
	 */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<int32> RefCount;

	/** Compressed bytecode size in bytes. 0 when the session has no bytecode, -1 when it has bytecode but no archive holds this shader. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<int64> CompressedSize;

	/** Uncompressed bytecode size in bytes. 0 when the session has no bytecode, -1 when it has bytecode but no archive holds this shader. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<int64> UncompressedSize;
};

/** Material parent chains for the assets of a session, resolved through the Asset Registry. */
USTRUCT(meta = (PythonType))
struct FShaderAuditMaterialHierarchy
{
	GENERATED_BODY()

	/** Asset object path as it appears in the shader table -> its package path. Only assets the Asset Registry resolved. */
	UPROPERTY(meta = (PythonReadOnly))
	TMap<FString, FString> MaterialPackage;

	/** Package path -> parent material package path. Roots are absent. Walk it repeatedly for the full chain. */
	UPROPERTY(meta = (PythonReadOnly))
	TMap<FString, FString> ParentPackage;
};

/**
 * Owns the editor's Shader Audit sessions and exposes them to Python. Load a session, pull its
 * shader table and query it in Python; the subsystem holds no query logic of its own.
 */
UCLASS(MinimalAPI)
class UShaderAuditEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** UEditorSubsystem */
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	const TArray<TSharedPtr<FShaderAuditSession>>& GetSessions() const;
	FOnShaderSHKFileLoaded& OnSessionLoaded();

	/** List every loaded session, including the ones opened in the Shader Audit tab. */
	UFUNCTION(meta = (PythonCallable), Category = "ShaderAudit")
	TArray<FShaderAuditSessionSummary> ListSessions() const;

	/**
	 * Load a session from a cooked build's SHK file (ShaderStableInfo-*.shk) and its sibling SHK
	 * files for the same shader format. Network paths prompt to copy the files to the local cache first.
	 *
	 * @param ShkPath		Any SHK file of the session.
	 * @param bLoadBytecode	Also attach the build's .ushaderbytecode archives when found, which fills the size columns.
	 * @return				The sessions that were loaded. Empty on failure.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "ShaderAudit")
	TArray<FShaderAuditSessionSummary> LoadSession(const FString& ShkPath, bool bLoadBytecode = true);

	/** Close a session. Returns false when no session has that id. */
	UFUNCTION(meta = (PythonCallable), Category = "ShaderAudit")
	bool CloseSession(int32 SessionId);

	/** Every SHK row of the session as columns. See FShaderAuditShaderTable. */
	UFUNCTION(meta = (PythonCallable), Category = "ShaderAudit")
	FShaderAuditShaderTable GetShaderTable(int32 SessionId) const;

	/** Resolve the material parent chains of the session's assets from the Asset Registry. Slow on large projects. */
	UFUNCTION(meta = (PythonCallable), Category = "ShaderAudit")
	FShaderAuditMaterialHierarchy GetMaterialHierarchy(int32 SessionId);

	/** Broadcast on the next tick after any session finishes loading, from Python or from the Shader Audit tab. */
	UPROPERTY(meta = (PythonReadOnly))
	FOnShaderAuditSessionLoaded OnShaderAuditSessionLoaded;

private:
	friend class FShaderAuditSubsystemExtension;

	void HandleSessionLoaded(int32 SessionId);

	FOnShaderSHKFileLoaded OnSessionLoadedDelegate;
	TSharedPtr<FShaderAuditSubsystemExtension> Extension;
	FTSTicker::FDelegateHandle PendingBroadcastHandle;
	TArray<int32> PendingLoadedSessionIds;
};
