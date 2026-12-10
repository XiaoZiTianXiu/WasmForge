// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "JsonDomBuilder.h"
#include "MeshOps/UnrealCanvasMeshData.h"

class FProperty;
class UClass;
class UDynamicMesh;
class UFunction;
class UGeometryScriptDebug;
struct FGeometryScriptMeshSelection;

/**
 * GeometryScript mesh operations exposed to Unreal Canvas by reflection.
 *
 * An op is any static GeometryScript function, in an allowlisted library, that
 * edits one UDynamicMesh in place, or reads it and writes other meshes (a hull,
 * a split's parts), and whose other parameters are plain values (numbers,
 * bools, enums, strings, vectors, rotations, and structs made of those, such
 * as transforms). Those values become the op's parameters, flattened to dotted
 * names ("Options.MaxIterations", "Transform.Rotation") so a client can render
 * them as plain fields. A selection parameter is left empty, which the allowed
 * functions read as the whole mesh. Other meshes and textures the function
 * reads (a boolean's tool mesh, a displacement map) are the op's Inputs, which
 * the caller passes as files. The meshes it writes are its Outputs. A
 * selection it takes is an Input too, made by an earlier call; a selection it
 * makes (the selection library's ops) is its result. The plain values it
 * reports (out-parameters and a returned value) are its Reports. A query
 * (bounds, counts, a comparison) only reads the mesh, and its reports are its
 * result. A list it takes (points, a polygon, per-vertex values) is an Input
 * too, made by an earlier call or given inline, and a list it makes is a
 * DataOutput. Some ops take no mesh at all (a circle path, a polygon union):
 * they are meshless.
 */
namespace UE::UnrealCanvasBridge::MeshOps
{
	/** Most meshes one op may write. A split makes one per part (per PolyGroup,
	 *  which can be thousands), each a new UObject and a .glb of its own. */
	inline constexpr int32 MaxWrittenMeshes = 64;

	struct FMeshOpDesc
	{
		/** "<Library key>.<Function>", e.g. "UVs.AutoGenerateXAtlasMeshUVs". Stable across label changes. */
		FString Id;
		/** Library group shown to users ("UVs", "Remeshing"). */
		FString Library;
		UClass* Class = nullptr;
		UFunction* Function = nullptr;
		FProperty* MeshParam = nullptr;
		/** UGeometryScriptDebug* parameter, when the function has one. */
		FProperty* DebugParam = nullptr;
		/** The op adds geometry (primitives), so it can start from an empty mesh. */
		bool bCreatesGeometry = false;
		/** The op works on mesh data a .glb does not carry (PolyGroups, sculpt layers). */
		bool bSidecarOnly = false;

		/** A mesh, texture, selection, skeleton or list the op reads besides
		 *  MeshParam: a boolean's tool mesh, a displacement map, the faces to extrude,
		 *  the bones to skin to, a polygon. */
		struct FInput
		{
			FProperty* Param = nullptr;
			bool bTexture = false;
			bool bSelection = false;
			/** A selection the op reads as the whole mesh when none is given, or a list it may go without (empty). */
			bool bOptional = false;
			/** For a selection: the mesh input whose elements it names ("SourceSelection" of
			 *  "SourceMesh"). Null when it names elements of the edited mesh. */
			FProperty* SelectionMesh = nullptr;
			/** A skeleton (a USkeleton param): the bones of a mesh the caller passes, as a transient skeleton. */
			bool bSkeleton = false;
			/** A list (points, a polygon, per-vertex values), passed as a UUnrealCanvasMeshData: one an earlier call made, or the call's inline items. */
			TOptional<FMeshDataParam> Data;
		};
		TArray<FInput> Inputs;

		/** The selection the op makes (the selection library's ops): its result. MeshParam is only read. */
		FProperty* SelectionOutParam = nullptr;

		/** A mesh the op writes besides MeshParam, which it then only reads: a
		 *  hull, a UV layout mesh, or a split's parts (bList). The op's result is
		 *  these meshes. A single one is written into a blank mesh the caller
		 *  passes, and GeometryScript returns it again through ReturnParam. */
		struct FOutput
		{
			FProperty* Param = nullptr;
			FProperty* ReturnParam = nullptr;
			bool bList = false;
		};
		TArray<FOutput> Outputs;
		/** A UDynamicMeshPool parameter, left null: the function allocates its meshes. */
		FProperty* MeshPoolParam = nullptr;

		/** The plain values the op reports, in parameter order: its out-parameters
		 *  (a count, a box, an array such as a split's material ID per part) and a
		 *  value it returns. */
		TArray<FProperty*> Reports;

		/** A list the op makes (an out-parameter or a returned value). One passed by
		 *  reference is also an optional input: GeometryScript edits it in place. */
		struct FDataOutput
		{
			FProperty* Param = nullptr;
			FMeshDataParam Type;
		};
		TArray<FDataOutput> DataOutputs;

		/** The op takes no mesh: it works on lists and values (a circle path, a polygon union). */
		bool bMeshless = false;
		/** The op only reads the mesh and reports values (a query): they are its result. */
		bool bQuery = false;

		/** The op runs on the game thread: it reads a texture, or allocates meshes (a list output). */
		bool bGameThread = false;

		/** Its result is something other than the edited mesh (meshes it writes, a selection, a query's values, a meshless op's lists), which it only reads. */
		bool ReadsOnly() const { return !Outputs.IsEmpty() || SelectionOutParam != nullptr || bQuery || bMeshless; }
	};

	/** Every allowlisted op. Built on first use. Game thread. */
	const TArray<FMeshOpDesc>& GetMeshOps();

	const FMeshOpDesc* FindMeshOp(const FString& Id);

	/** The ListMeshOps entry for one op: id, library, label, description, params. Game thread. */
	FJsonDomBuilder::FObject DescribeMeshOp(const FMeshOpDesc& Op);

	/**
	 * One op call with its parameter buffer: C++ defaults first, then the
	 * caller's arguments. Bind on the game thread. Invoke may run on a worker
	 * thread (the game thread when the op's bGameThread is set), as long as the
	 * caller keeps the mesh, input and debug objects reachable (from an
	 * FGCObject) and nothing else uses them meanwhile.
	 */
	class FBoundMeshOp
	{
	public:
		static TUniquePtr<FBoundMeshOp> Bind(const FMeshOpDesc& Op, const TSharedPtr<FJsonObject>& Args, FString& OutError);
		~FBoundMeshOp();
		UE_NONCOPYABLE(FBoundMeshOp);

		/** Runs the op on Mesh. Inputs holds the object for each of the op's Inputs, by parameter name
		 *  (a UUnrealCanvasMeshSelection for a selection, a UUnrealCanvasMeshData for a list; an optional one may be missing).
		 *  Blanks holds an empty mesh for each of its single Outputs, in order, which the op writes.
		 *  OutWritten receives every mesh the op wrote, in Outputs order (a list's parts in its order).
		 *  OutSelection, when given, receives the selection the op made (SelectionOutParam).
		 *  OutOutputs receives the values it reports (Reports), by parameter name.
		 *  OutData receives the lists it made (DataOutputs), by parameter name. False with OutError on failure. */
		bool Invoke(UDynamicMesh* Mesh, const TMap<FName, UObject*>& Inputs, const TArray<UDynamicMesh*>& Blanks,
			UGeometryScriptDebug* Debug, TArray<UDynamicMesh*>& OutWritten, FGeometryScriptMeshSelection* OutSelection,
			FJsonDomBuilder::FObject& OutOutputs, TArray<TPair<FName, FMeshDataValue>>& OutData, TArray<FString>& OutWarnings, FString& OutError);

		const FMeshOpDesc& GetOp() const { return *Op; }

		/** The bound value of a top-level integer parameter, if the op has one by that name. */
		TOptional<int32> GetIntArg(FName Param) const;

	private:
		explicit FBoundMeshOp(const FMeshOpDesc& InOp);

		const FMeshOpDesc* Op = nullptr;
		uint8* Buffer = nullptr;
		/** UV channels to create on the edited mesh before the op runs: the values of
		 *  params named exactly UVChannel, UVSetIndex or TargetUVChannel (the edited
		 *  mesh's channel), each below MAX_STATIC_TEXCOORDS. A channel another param
		 *  names (SourceUVChannel, on an input mesh) is only range-checked. An op
		 *  whose result is not the edited mesh (ReadsOnly) only reads it: its
		 *  channels must exist instead. A query has none: it checks its channel
		 *  itself and reports whether it exists. */
		TArray<int32> UVChannels;
	};
}
