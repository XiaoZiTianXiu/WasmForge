// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshOps/UnrealCanvasMeshOpsTools.h"

#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "DynamicMesh/DynamicBoneAttribute.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicVertexSkinWeightsAttribute.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Engine/Texture2D.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "Hash/Blake3.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"
#include "JsonDomBuilder.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "UnrealCanvasBridgeJsonHelpers.h"
#include "UnrealCanvasGltfExport.h"
#include "MeshOps/UnrealCanvasMeshBakeTool.h"
#include "MeshOps/UnrealCanvasMeshData.h"
#include "MeshOps/UnrealCanvasMeshDataPreview.h"
#include "MeshOps/UnrealCanvasMeshIO.h"
#include "MeshOps/UnrealCanvasMeshOps.h"
#include "MeshOps/UnrealCanvasMeshSelection.h"
#include "MeshOps/UnrealCanvasMeshSidecar.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ModelContextProtocolToolResults.h"
#include "Reflection/UnrealCanvasReflectionTools.h"
#include "UDynamicMesh.h"
#include "UObject/GCObject.h"
#include "UObject/Package.h"
#include "Utilities/GLTFProxyMaterialUtilities.h"

#include <atomic>

using UE::ModelContextProtocol::MakeErrorResult;
using UE::ModelContextProtocol::MakeTextResult;

namespace UE::UnrealCanvasBridge::MeshOps
{
namespace
{
	/** Enough for any chain a person builds; a bound on what one request can queue. */
	constexpr int32 MaxOpsPerCall = 32;

	/**
	 * Most distinct material IDs a result may use, or the input's slot count
	 * plus its mesh inputs' when that is larger. Ops take a material ID from
	 * the caller, and every ID used becomes a slot, a section and a material in
	 * the export.
	 */
	constexpr int32 MaxMaterialSlots = 256;

	/** Largest mesh an op that repeats a mesh input may build. */
	constexpr int64 MaxRepeatedTriangles = 20'000'000;

	/**
	 * Op chains that run at once. Each has a thread of its own, so this is what
	 * bounds the threads, CPU and memory that overlapping calls take. Later calls
	 * wait their turn, in order, before they load their input.
	 */
	constexpr int32 MaxRunningChains = 2;

	/** Largest side of a texture input. GeometryScript reads it as a float image. */
	constexpr int32 MaxTextureSize = 4096;

	/** Stack of an op chain's thread. Polygon clipping (the polygon list ops)
	 *  recurses once per nesting level of its result. */
	constexpr uint32 ChainStackSize = 16 * 1024 * 1024;

	struct FInputFile
	{
		FString Path;
		FString Hash;
		/** Or, for a selection input, the path of the UUnrealCanvasMeshSelection an earlier call returned. */
		FString Selection;
		/** Or, for a list input, the path of the UUnrealCanvasMeshData an earlier call returned... */
		FString Data;
		/** ...or its items, inline (bItems), with an index list's type and a path's closing when given. */
		TArray<TSharedPtr<FJsonValue>> Items;
		bool bItems = false;
		FString IndexType;
		TOptional<bool> bClosed;
	};

	struct FOpRequest
	{
		FString Id;
		TSharedPtr<FJsonObject> Args;
		/** The op's mesh, texture, selection, skeleton and list inputs (FMeshOpDesc::Inputs), by parameter name. An array:
		 *  a TMap would match names regardless of case. */
		TArray<TPair<FString, FInputFile>> Inputs;
	};

	/**
	 * The Unreal Canvas storage root Path is in, after making it absolute and
	 * collapsing "." and ".." (so ".." cannot climb out of a store), or empty:
	 * a network path, a path that cannot be collapsed, or one with neither
	 * storage shape. The mesh tools only read inputs in the same store as the
	 * call's main input.
	 */
	FString CanonicalStorageRoot(const FString& Path, FString* OutCanonical = nullptr)
	{
		if (Path.StartsWith(TEXT("\\\\")) || Path.StartsWith(TEXT("//")))
		{
			return FString();
		}
		FString Full = FPaths::ConvertRelativePathToFull(Path);
		if (!FPaths::CollapseRelativeDirectories(Full))
		{
			return FString();
		}
		FPaths::NormalizeFilename(Full);
		if (Full.Contains(TEXT("/../")) || Full.StartsWith(TEXT("//")))
		{
			return FString();
		}
		if (OutCanonical)
		{
			*OutCanonical = Full;
		}
		return UUnrealCanvasAssetConversionCache::DeriveStorageRoot(Full);
	}

	/** Largest texture input file read into memory to decode. */
	constexpr int64 MaxTextureFileBytes = 256ll * 1024 * 1024;

	/**
	 * An image file as a transient texture whose source holds the whole image,
	 * which is what GeometryScript's texture reads use in the editor (at full
	 * precision, so a 16-bit height map stays 16-bit). CreateTransient supplies
	 * the platform data those reads check for. The file must be in StoreRoot
	 * (the call's main input's store), and its bytes must have the SHA-256
	 * given. The size is read from the header before decoding. Game thread.
	 */
	UTexture2D* LoadInputTexture(const FInputFile& File, const FString& StoreRoot, FString& OutError)
	{
		const FString Name = FPaths::GetCleanFilename(File.Path);
		FString Normalized;
		const FString Root = CanonicalStorageRoot(File.Path, &Normalized);
		if (Root.IsEmpty() || StoreRoot.IsEmpty() || !Root.Equals(StoreRoot, ESearchCase::IgnoreCase)
			|| !UUnrealCanvasAssetConversionCache::IsValidArtifactHash(File.Hash))
		{
			OutError = FString::Printf(TEXT("%s: an image input must be a file in the input mesh's Unreal Canvas storage, with its SHA-256."), *Name);
			return nullptr;
		}
		const int64 FileBytes = IFileManager::Get().FileSize(*Normalized);
		TArray64<uint8> Bytes;
		if (FileBytes <= 0 || FileBytes > MaxTextureFileBytes || !FFileHelper::LoadFileToArray(Bytes, *Normalized))
		{
			OutError = FileBytes > MaxTextureFileBytes
				? FString::Printf(TEXT("%s is larger than %lld MB."), *Name, MaxTextureFileBytes / (1024 * 1024))
				: FString::Printf(TEXT("Could not read the image %s."), *Name);
			return nullptr;
		}
		if (!UUnrealCanvasAssetConversionCache::ArtifactHashMatches(Bytes, File.Hash))
		{
			OutError = FString::Printf(TEXT("%s is not the file its hash names."), *Name);
			return nullptr;
		}
		IImageWrapperModule& Wrappers = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const EImageFormat Format = Wrappers.DetectImageFormat(Bytes.GetData(), Bytes.Num());
		const TSharedPtr<IImageWrapper> Header = Format != EImageFormat::Invalid ? Wrappers.CreateImageWrapper(Format) : nullptr;
		if (!Header || !Header->SetCompressed(Bytes.GetData(), Bytes.Num()))
		{
			OutError = FString::Printf(TEXT("Could not read the image %s."), *Name);
			return nullptr;
		}
		if (Header->GetWidth() > MaxTextureSize || Header->GetHeight() > MaxTextureSize)
		{
			OutError = FString::Printf(TEXT("%s is %lldx%lld; a texture input can be at most %d on a side."),
				*Name, Header->GetWidth(), Header->GetHeight(), MaxTextureSize);
			return nullptr;
		}
		FImage Image;
		if (!FImageUtils::DecompressImage(Bytes.GetData(), Bytes.Num(), Image))
		{
			OutError = FString::Printf(TEXT("Could not read the image %s."), *Name);
			return nullptr;
		}
		UTexture2D* Texture = UTexture2D::CreateTransient(1, 1, PF_B8G8R8A8);
		if (!Texture)
		{
			OutError = TEXT("Could not create a texture.");
			return nullptr;
		}
		Texture->Source.Init(Image);
		// Displacement and other data maps are linear.
		Texture->SRGB = false;
		return Texture;
	}

	/** One op's mesh, texture, selection, skeleton or list input, as loaded for the run. */
	struct FOpInput
	{
		int32 OpIndex = INDEX_NONE;
		FName Param;
		bool bTexture = false;
		bool bSelection = false;
		/** A skeleton: Mesh is the rigged mesh passed for it, and Skeleton is made from its bones. */
		bool bSkeleton = false;
		/** A list: one an earlier call made, or one made here from inline items. */
		bool bData = false;
		/** For a selection of a mesh input (not the edited mesh): that input's parameter. */
		FName SelectionMesh;
		FInputFile File;
		TSharedPtr<FMeshLoad> Mesh;
		TObjectPtr<UTexture2D> Texture;
		TObjectPtr<UUnrealCanvasMeshSelection> Selection;
		TObjectPtr<USkeleton> Skeleton;
		TObjectPtr<UUnrealCanvasMeshData> Data;
	};

	/** Held selections are named UnrealCanvasMeshSelection_<GUID digits> in the transient package. */
	const TCHAR* const HeldSelectionPrefix = TEXT(".UnrealCanvasMeshSelection_");

	/** Whether Path has the shape of a held selection's path. Checked before any lookup:
	 *  a lookup makes FNames of the path's parts, and an FName of NAME_SIZE characters
	 *  or more is a fatal check. */
	bool IsHeldSelectionPath(const FString& Path)
	{
		const FString Prefix = GetTransientPackage()->GetPathName() + HeldSelectionPrefix;
		if (Path.Len() != Prefix.Len() + 32 || !Path.StartsWith(Prefix, ESearchCase::CaseSensitive))
		{
			return false;
		}
		for (int32 I = Prefix.Len(); I < Path.Len(); ++I)
		{
			if (!FChar::IsHexDigit(Path[I]))
			{
				return false;
			}
		}
		return true;
	}

	/** Hex of the BLAKE3 hash of a selection's type, sorted element IDs and the hash of its mesh. */
	FString SelectionContentHash(EGeometryScriptMeshSelectionType Type, TArray<int32> Ids, const FString& MeshHash)
	{
		Ids.Sort();
		FBlake3 Hasher;
		const uint8 TypeByte = uint8(Type);
		Hasher.Update(&TypeByte, 1);
		Hasher.Update(Ids.GetData(), Ids.Num() * sizeof(int32));
		const FTCHARToUTF8 Mesh(*MeshHash.ToLower());
		Hasher.Update(Mesh.Get(), Mesh.Length());
		return LexToString(Hasher.Finalize());
	}

	struct FOpResult
	{
		FString Id;
		double Ms = 0.0;
		FJsonDomBuilder::FObject Outputs;
		/** The lists the op made, by parameter name. */
		TArray<TPair<FName, FMeshDataValue>> Data;
		/** The same, held for the caller (made on the game thread by HoldData; kept by HeldLists). */
		TArray<TPair<FName, UUnrealCanvasMeshData*>> Held;
		/** Its lists are of the mesh the call read: it is a query, after only queries and meshless ops. */
		bool bOfInputMesh = false;
		TArray<FString> Warnings;
	};

	/**
	 * A mesh an op wrote from Read (a split's part, a copied selection, a hull)
	 * gets Read's bone count but not its bones: GeometryScript matches the bone
	 * attribute by size (EnableMatchingAttributes), names nothing, and copies
	 * the vertices' bone weights when it copies vertices at all. Weights name
	 * Read's bones, so a written mesh that has some takes them. One with none
	 * (new geometry, such as a hull) has nothing the bones could drive: they go.
	 * Thread of RunOps.
	 */
	void SettleWrittenBones(UDynamicMesh* Written, const UDynamicMesh* Read)
	{
		enum class EBones : uint8 { Leave, Adopt, Drop };
		EBones What = EBones::Leave;
		Written->ProcessMesh([&What](const UE::Geometry::FDynamicMesh3& W)
		{
			const UE::Geometry::FDynamicMeshAttributeSet* Target = W.HasAttributes() ? W.Attributes() : nullptr;
			const UE::Geometry::FDynamicMeshBoneNameAttribute* Names = Target && Target->HasBones() ? Target->GetBoneNames() : nullptr;
			if (!Names)
			{
				return;
			}
			for (int32 Bone = 0; Bone < Names->Num(); ++Bone)
			{
				if (!Names->GetValue(Bone).IsNone())
				{
					return;
				}
			}
			What = EBones::Drop;
			UE::AnimationCore::FBoneWeights Weights;
			for (const TPair<FName, TUniquePtr<UE::Geometry::FDynamicMeshVertexSkinWeightsAttribute>>& Profile : Target->GetSkinWeightsAttributes())
			{
				for (const int32 Vid : W.VertexIndicesItr())
				{
					Profile.Value->GetValue(Vid, Weights);
					if (Weights.Num() > 0)
					{
						What = EBones::Adopt;
						return;
					}
				}
			}
		});
		if (What == EBones::Leave)
		{
			return;
		}
		Read->ProcessMesh([Written, What](const UE::Geometry::FDynamicMesh3& R)
		{
			const UE::Geometry::FDynamicMeshAttributeSet* Source = R.HasAttributes() ? R.Attributes() : nullptr;
			Written->EditMesh([Source, What](UE::Geometry::FDynamicMesh3& W)
			{
				UE::Geometry::FDynamicMeshAttributeSet* Target = W.Attributes();
				if (What == EBones::Adopt && Source && Source->HasBones() && Source->GetNumBones() == Target->GetNumBones())
				{
					Target->CopyBoneAttributes(*Source);
				}
				else if (What == EBones::Drop)
				{
					Target->DisableBones();
				}
			});
		});
	}

	/** Size and material IDs of a mesh about to be written. */
	struct FMeshStats
	{
		int32 Triangles = 0;
		int32 Vertices = 0;
		int32 UVChannels = 0;
		/** The material IDs its triangles use, ascending. */
		TArray<int32> UsedMaterialIds;
	};

	/** Any thread, while nothing else edits Mesh. */
	FMeshStats MeasureMesh(const UDynamicMesh* Mesh)
	{
		FMeshStats Stats;
		TSet<int32> Used;
		Mesh->ProcessMesh([&Stats, &Used](const UE::Geometry::FDynamicMesh3& M)
		{
			Stats.Triangles = M.TriangleCount();
			Stats.Vertices = M.VertexCount();
			const UE::Geometry::FDynamicMeshAttributeSet* Attributes = M.HasAttributes() ? M.Attributes() : nullptr;
			Stats.UVChannels = Attributes ? Attributes->NumUVLayers() : 0;
			const UE::Geometry::FDynamicMeshMaterialAttribute* Ids = Attributes ? Attributes->GetMaterialID() : nullptr;
			for (const int32 Tid : M.TriangleIndicesItr())
			{
				Used.Add(Ids ? Ids->GetValue(Tid) : 0);
			}
		});
		Stats.UsedMaterialIds = Used.Array();
		Stats.UsedMaterialIds.Sort();
		return Stats;
	}

	FJsonDomBuilder::FObject StatsJson(const FMeshStats& Stats, int32 Materials)
	{
		FJsonDomBuilder::FObject Json;
		Json.Set(TEXT("triangles"), Stats.Triangles);
		Json.Set(TEXT("vertices"), Stats.Vertices);
		Json.Set(TEXT("uvChannels"), Stats.UVChannels);
		Json.Set(TEXT("materials"), Materials);
		return Json;
	}

	/** One .glb a call wrote, for its result. */
	struct FWrittenFile
	{
		FMeshOutput Output;
		FMeshStats Stats;
		int32 Materials = 0;
	};

	/** {path, sidecarPath, stats} of a written .glb, for a reply. */
	FJsonDomBuilder::FObject FileEntryJson(const FWrittenFile& File)
	{
		FJsonDomBuilder::FObject Entry;
		Entry.Set(TEXT("path"), ForwardSlashes(File.Output.GlbPath));
		if (!File.Output.SidecarPath.IsEmpty())
		{
			Entry.Set(TEXT("sidecarPath"), ForwardSlashes(File.Output.SidecarPath));
		}
		Entry.Set(TEXT("stats"), StatsJson(File.Stats, File.Materials));
		return Entry;
	}

	/** A transient glTF proxy material named after Name (made unique), which exports exactly
	 *  its parameters; null without the glTF exporter's base material. Game thread. */
	UMaterialInstanceConstant* NewGltfMaterial(const FString& Name)
	{
		if (!FGLTFProxyMaterialUtilities::GetBaseMaterial(EGLTFJsonShadingModel::Default))
		{
			return nullptr;
		}
		return FGLTFProxyMaterialUtilities::CreateProxyMaterial(EGLTFJsonShadingModel::Default, GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceConstant::StaticClass(), FName(*Name)), RF_Transient);
	}

	class FRunMeshOpsJob;
	// Game thread only. GPendingChains holds every call not yet on a worker:
	// waiting for a slot, granted one (its Begin still on the editor timer), or
	// loading its input. StopMeshOps fails them all.
	int32 GRunningChains = 0;
	TArray<TSharedRef<FRunMeshOpsJob>> GPendingChains;
	// Set by StopMeshOps; read by workers too.
	std::atomic<bool> GMeshOpsStopped{false};

	bool MeshOpsStopping()
	{
		return GMeshOpsStopped.load() || IsEngineExitRequested();
	}

	/**
	 * One RunMeshOps call:
	 *   game thread   bind the ops, load the input and each op's inputs (FMeshLoad, LoadInputTexture)
	 *   worker        run the ops (the game thread when an op reads a texture or makes meshes)
	 *   game thread   write the output, or each mesh the last op wrote (WriteMeshOutput)
	 */
	class FRunMeshOpsJob : public TSharedFromThis<FRunMeshOpsJob>, public FGCObject
	{
	public:
		FString InputPath;
		FString InputHash;
		TArray<FOpRequest> Requests;
		FString OutBase;
		/** Holds a selection or the lists the call makes until ReleaseExecutionScope(ScopeId). Made up when the caller passes none. */
		FString ScopeId;
		/** Also write a .glb that draws the lists the last op makes (BuildDataPreview). */
		bool bPreview = false;
		IModelContextProtocolTool::FResultCallback OnComplete;

		void Start()
		{
			check(IsInGameThread());
			if (MeshOpsStopping())
			{
				Fail(TEXT("The editor is shutting down."));
				return;
			}
			StartSeconds = FPlatformTime::Seconds();
			PruneOldOutputs();
			PruneSidecarStore();

			for (const FOpRequest& Request : Requests)
			{
				const FMeshOpDesc* Op = FindMeshOp(Request.Id);
				if (!Op)
				{
					Fail(FString::Printf(TEXT("Unknown mesh op '%s'. ListMeshOps lists the available ops."), *Request.Id));
					return;
				}
				FString Error;
				TUniquePtr<FBoundMeshOp> Bound = FBoundMeshOp::Bind(*Op, Request.Args, Error);
				if (!Bound)
				{
					Fail(Error);
					return;
				}
				BoundOps.Add(MoveTemp(Bound));

				// Exactly the op's inputs, by the names ListMeshOps lists.
				const int32 OpIndex = BoundOps.Num() - 1;
				for (const FMeshOpDesc::FInput& In : Op->Inputs)
				{
					const FString Name = In.Param->GetName();
					const FString Label = In.Param->GetDisplayNameText().ToString();
					const TPair<FString, FInputFile>* Given = Request.Inputs.FindByPredicate([&Name](const TPair<FString, FInputFile>& Pair)
					{
						return Pair.Key.Equals(Name, ESearchCase::CaseSensitive);
					});
					if (!Given && In.bOptional)
					{
						continue;
					}
					const bool bGivenData = Given && (!Given->Value.Data.IsEmpty() || Given->Value.bItems);
					if (!Given || In.bSelection == Given->Value.Selection.IsEmpty() || In.Data.IsSet() != bGivenData)
					{
						Fail(FString::Printf(TEXT("%s needs its %s input: pass %s in its 'inputs' as \"%s\"."), *Op->Id, *Label,
							In.Data ? *FString::Printf(TEXT("{data} (a %s list an earlier call returned) or {items: [...]}"), DataKindName(In.Data->Kind))
							: In.bSelection ? TEXT("{selection} (a selection an earlier call returned)") : TEXT("{path, hash}"), *Name));
						return;
					}
					FOpInput& Added = OpInputs.AddDefaulted_GetRef();
					Added.OpIndex = OpIndex;
					Added.Param = In.Param->GetFName();
					Added.bTexture = In.bTexture;
					Added.bSelection = In.bSelection;
					Added.bSkeleton = In.bSkeleton;
					Added.bData = In.Data.IsSet();
					Added.File = Given->Value;
					if (In.Data)
					{
						const EUnrealCanvasMeshDataKind Kind = In.Data->Kind;
						if (Given->Value.bItems && !Given->Value.Data.IsEmpty())
						{
							Fail(FString::Printf(TEXT("The %s input of %s has both a list (data) and items: pass one."), *Label, *Op->Id));
							return;
						}
						if (!Given->Value.bItems && (!Given->Value.IndexType.IsEmpty() || Given->Value.bClosed.IsSet()))
						{
							Fail(FString::Printf(TEXT("The %s input of %s: indexType and closed go with items; a list keeps its own."), *Label, *Op->Id));
							return;
						}
						if (Given->Value.bItems)
						{
							FMeshDataValue Value;
							FString Why;
							if (!DataFromJson(Kind, Given->Value.Items, Value, Why))
							{
								Fail(FString::Printf(TEXT("The %s items of %s: %s"), *Label, *Op->Id, *Why));
								return;
							}
							if (!Given->Value.IndexType.IsEmpty())
							{
								// Not the enum's generated _MAX, which a name lookup also finds.
								const int64 Type = StaticEnum<EGeometryScriptIndexType>()->GetValueByNameString(Given->Value.IndexType);
								if (Kind != EUnrealCanvasMeshDataKind::Index || Type < 0 || Type > int64(EGeometryScriptIndexType::PolygroupID))
								{
									Fail(FString::Printf(TEXT("The %s items of %s: indexType applies to index lists, as Any, Triangle, Edge, Vertex, MaterialID or PolygroupID."), *Label, *Op->Id));
									return;
								}
								Value.IndexType = EGeometryScriptIndexType(Type);
							}
							if (Given->Value.bClosed.IsSet())
							{
								// Only a PolyPath carries it (path: true in ListMeshOps); any other list would drop it.
								if (In.Data->Container != EMeshDataContainer::PolyPath)
								{
									Fail(FString::Printf(TEXT("The %s items of %s: closed applies to a path input (path: true in ListMeshOps)."), *Label, *Op->Id));
									return;
								}
								Value.bClosed = *Given->Value.bClosed;
							}
							// Not held: it lives for this call.
							Added.Data = NewObject<UUnrealCanvasMeshData>(GetTransientPackage(), DataClassOf(Kind), NAME_None, RF_Transient);
							Added.Data->Value = MoveTemp(Value);
						}
						else
						{
							if (!IsHeldDataPath(Given->Value.Data))
							{
								Fail(FString::Printf(TEXT("The %s input is not a list RunMeshOps returned."), *Label));
								return;
							}
							Added.Data = FindObject<UUnrealCanvasMeshData>(nullptr, *Given->Value.Data);
							if (!IsValid(Added.Data))
							{
								Fail(FString::Printf(TEXT("The %s list is no longer in the editor: a list is held until the scope of the call that made it is released. Run the op that makes it again."), *Label));
								return;
							}
							if (Added.Data->Value.Kind != Kind)
							{
								Fail(FString::Printf(TEXT("The %s input takes a %s list, and was given a %s list."), *Label, DataKindName(Kind), DataKindName(Added.Data->Value.Kind)));
								return;
							}
						}
						continue;
					}
					if (In.bSelection)
					{
						if (!IsHeldSelectionPath(Given->Value.Selection))
						{
							Fail(FString::Printf(TEXT("The %s input is not a selection RunMeshOps returned."), *Label));
							return;
						}
						Added.Selection = FindObject<UUnrealCanvasMeshSelection>(nullptr, *Given->Value.Selection);
						if (!IsValid(Added.Selection))
						{
							Fail(FString::Printf(TEXT("The %s selection is no longer in the editor: a selection is held until the scope of the call that made it is released. Run the op that makes it again."), *Label));
							return;
						}
						Added.SelectionMesh = In.SelectionMesh ? In.SelectionMesh->GetFName() : NAME_None;
					}
				}
				// A selection names elements of one mesh, as it was read. One of the edited
				// mesh fits only the mesh the call starts from, which only an op after
				// nothing but queries sees; one of a mesh input ("SourceSelection") fits
				// only that input.
				for (const FOpInput& In : OpInputs)
				{
					if (In.OpIndex != OpIndex || !In.bSelection)
					{
						continue;
					}
					const FOpInput* OfInput = In.SelectionMesh.IsNone() ? nullptr : OpInputs.FindByPredicate([&In](const FOpInput& Other)
					{
						return Other.OpIndex == In.OpIndex && Other.Param == In.SelectionMesh;
					});
					// Queries leave the mesh as the call loaded it.
					bool bAfterEdit = false;
					for (int32 Earlier = 0; Earlier < OpIndex; ++Earlier)
					{
						bAfterEdit |= !BoundOps[Earlier]->GetOp().bQuery && !BoundOps[Earlier]->GetOp().bMeshless;
					}
					if (!OfInput && bAfterEdit)
					{
						Fail(FString::Printf(TEXT("%s takes a selection, which names elements of the mesh its call starts from, so only queries may run before it in its call."), *Op->Id));
						return;
					}
					if (!In.Selection->MeshHash.Equals(OfInput ? OfInput->File.Hash : InputHash, ESearchCase::IgnoreCase))
					{
						Fail(FString::Printf(TEXT("The %s selection was made on another mesh than its %s."), *In.Param.ToString(),
							OfInput ? *OfInput->Param.ToString() : TEXT("input mesh")));
						return;
					}
				}
				for (const TPair<FString, FInputFile>& Given : Request.Inputs)
				{
					if (!Op->Inputs.ContainsByPredicate([&Given](const FMeshOpDesc::FInput& In) { return In.Param->GetName().Equals(Given.Key, ESearchCase::CaseSensitive); }))
					{
						Fail(FString::Printf(TEXT("%s has no input '%s'."), *Op->Id, *Given.Key));
						return;
					}
				}
			}
			// An op that writes other meshes (a hull, a split's parts) ends its call:
			// they are the result, not the mesh the chain edits. One that makes a
			// selection runs alone: the selection is held as one of the mesh the call
			// starts from, which an earlier op would have changed. A query may run
			// anywhere: it leaves the mesh as it was.
			for (int32 Index = 0; Index < BoundOps.Num(); ++Index)
			{
				const FMeshOpDesc& Op = BoundOps[Index]->GetOp();
				if (Op.SelectionOutParam && BoundOps.Num() > 1)
				{
					Fail(FString::Printf(TEXT("%s makes a selection of the mesh its call starts from, so it must be the only op in its call."), *Op.Id));
					return;
				}
				if (!Op.Outputs.IsEmpty() && Index + 1 < BoundOps.Num())
				{
					Fail(FString::Printf(TEXT("%s makes new meshes, which are its call's result, so it must be the last op in its call."), *Op.Id));
					return;
				}
				if (!Op.DataOutputs.IsEmpty() && Index + 1 < BoundOps.Num())
				{
					Fail(FString::Printf(TEXT("%s makes lists, which are part of its call's result, so it must be the last op in its call."), *Op.Id));
					return;
				}
			}
			// An op that reads an image or makes a mesh per part runs on the game
			// thread, so it runs alone: in a chain it would take the other ops off
			// their worker too.
			if (BoundOps.Num() > 1)
			{
				if (const TUniquePtr<FBoundMeshOp>* Alone = BoundOps.FindByPredicate([](const TUniquePtr<FBoundMeshOp>& B) { return B->GetOp().bGameThread; }))
				{
					Fail(FString::Printf(TEXT("%s runs on the game thread (it reads an image or makes a mesh per part), so it must be the only op in its call."),
						*(*Alone)->GetOp().Id));
					return;
				}
			}
			// Every file a call reads comes from one Unreal Canvas store: the main input's,
			// or with no main input (a primitive, then an append) the first mesh
			// input's. An image input needs a main input (see LoadInputTexture).
			{
				const FOpInput* FirstMesh = OpInputs.FindByPredicate([](const FOpInput& In) { return !In.bTexture && !In.bSelection && !In.bData; });
				const FString StoreRoot = !InputPath.IsEmpty() ? CanonicalStorageRoot(InputPath)
					: FirstMesh ? CanonicalStorageRoot(FirstMesh->File.Path) : FString();
				for (const FOpInput& In : OpInputs)
				{
					if (!In.bTexture && !In.bSelection && !In.bData && (StoreRoot.IsEmpty() || !CanonicalStorageRoot(In.File.Path).Equals(StoreRoot, ESearchCase::IgnoreCase)))
					{
						Fail(FString::Printf(TEXT("The %s input must be a file in Unreal Canvas storage, the same store as the call's other files."), *In.Param.ToString()));
						return;
					}
				}
			}
			// The first op on a mesh decides whether the call needs one: meshless ops take none.
			const TUniquePtr<FBoundMeshOp>* FirstOnMesh = BoundOps.FindByPredicate([](const TUniquePtr<FBoundMeshOp>& B) { return !B->GetOp().bMeshless; });
			if (InputPath.IsEmpty() && FirstOnMesh && !(*FirstOnMesh)->GetOp().bCreatesGeometry)
			{
				Fail(FString::Printf(TEXT("%s needs an input mesh: pass inputPath and inputHash. Only ops that create geometry (primitives) and meshless ops can start from nothing."),
					*(*FirstOnMesh)->GetOp().Id));
				return;
			}

			GPendingChains.Add(AsShared());
			if (GRunningChains >= MaxRunningChains)
			{
				return;
			}
			++GRunningChains;
			bHoldsSlot = true;
			Begin();
		}

		void Fail(const FString& Message)
		{
			Finish(MakeErrorResult(Message));
		}

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			Collector.AddReferencedObject(Debug);
			for (FOpInput& In : OpInputs)
			{
				Collector.AddReferencedObject(In.Texture);
				Collector.AddReferencedObject(In.Selection);
				Collector.AddReferencedObject(In.Skeleton);
				Collector.AddReferencedObject(In.Data);
			}
			// Changed on the game thread only, unlike OpResults, which the ops' thread appends to.
			Collector.AddReferencedObjects(HeldLists);
			// All changed on the game thread only.
			Collector.AddReferencedObjects(Blanks);
			Collector.AddReferencedObjects(Parts);
			Collector.AddReferencedObject(PreviewMesh);
			Collector.AddReferencedObjects(PreviewMaterials);
			for (TArray<TObjectPtr<UMaterialInterface>>& Materials : WrittenMaterials)
			{
				Collector.AddReferencedObjects(Materials);
			}
		}

		virtual FString GetReferencerName() const override
		{
			return TEXT("FRunMeshOpsJob");
		}

	private:
		/** Game thread, holding a chain slot: load the input, then run the ops. */
		void Begin()
		{
			// A granted call begins from the editor timer and may have been failed
			// meanwhile, by StopMeshOps.
			if (bFinished)
			{
				return;
			}
			if (MeshOpsStopping())
			{
				Fail(TEXT("The editor is shutting down."));
				return;
			}
			BeginSeconds = FPlatformTime::Seconds();
			Debug = NewObject<UGeometryScriptDebug>(GetTransientPackage(), NAME_None, RF_Transient);
			// The blank meshes the last op writes into (a hull's), made here: the ops
			// may run on a worker, where no UObject can be made.
			for (const FMeshOpDesc::FOutput& Out : BoundOps.Last()->GetOp().Outputs)
			{
				if (!Out.bList)
				{
					Blanks.Add(NewObject<UDynamicMesh>(GetTransientPackage(), NAME_None, RF_Transient));
				}
			}
			// A preview draws the lists the last op makes, when it makes any a preview draws.
			if (bPreview)
			{
				bDrawPreview = BoundOps.Last()->GetOp().DataOutputs.ContainsByPredicate([](const FMeshOpDesc::FDataOutput& Out) { return IsDrawnData(Out.Type); });
				if (!bDrawPreview)
				{
					PreviewWarnings.Add(TEXT("No preview: the last op makes no points, paths, polygons or transforms."));
				}
			}

			for (FOpInput& In : OpInputs)
			{
				if (In.bTexture)
				{
					FString Error;
					In.Texture = LoadInputTexture(In.File, CanonicalStorageRoot(InputPath), Error);
					if (!In.Texture)
					{
						Fail(Error);
						return;
					}
				}
			}

			// The input and each op's mesh inputs load at once; the ops start when the last is in.
			Input = MakeShared<FMeshLoad>(InputPath, InputHash);
			TArray<TSharedPtr<FMeshLoad>> Loads = { Input };
			for (FOpInput& In : OpInputs)
			{
				if (!In.bTexture && !In.bSelection && !In.bData)
				{
					In.Mesh = MakeShared<FMeshLoad>(In.File.Path, In.File.Hash);
					Loads.Add(In.Mesh);
				}
			}
			PendingLoads = Loads.Num();
			for (const TSharedPtr<FMeshLoad>& Load : Loads)
			{
				// A load that failed at once has finished the job and cancelled the rest.
				if (bFinished)
				{
					return;
				}
				Load->Start([Self = AsShared()](const FString& Error)
				{
					// Finish cancels the loads, which drops these callbacks. Checked anyway:
					// a finished job must never start its ops.
					if (Self->bFinished)
					{
						return;
					}
					if (!Error.IsEmpty())
					{
						Self->Fail(Error);
						return;
					}
					if (--Self->PendingLoads == 0)
					{
						Self->InputsLoaded();
					}
				});
			}
		}

		/** Game thread, once the input and every mesh input have loaded. */
		void InputsLoaded()
		{
			ResolveMs = MsSince(BeginSeconds);
			// Element IDs depend on how the mesh was read (the sidecar's exact mesh,
			// or a new import of the .glb): a selection fits only a mesh read its way.
			for (const FOpInput& In : OpInputs)
			{
				if (!In.bSelection)
				{
					continue;
				}
				const FOpInput* OfInput = In.SelectionMesh.IsNone() ? nullptr : OpInputs.FindByPredicate([&In](const FOpInput& Other)
				{
					return Other.OpIndex == In.OpIndex && Other.Param == In.SelectionMesh;
				});
				const FString& Source = OfInput ? OfInput->Mesh->Source : Input->Source;
				if (In.Selection->Source != Source)
				{
					Fail(FString::Printf(TEXT("The %s selection was made on the mesh read from its %s, and this call read it from its %s. Run the op that makes it again."),
						*In.Param.ToString(), *In.Selection->Source, *Source));
					return;
				}
			}
			// A skeleton input is the bones of the mesh passed for it, made into a
			// skeleton here: no UObject can be made on the ops' worker.
			for (FOpInput& In : OpInputs)
			{
				if (In.bSkeleton)
				{
					FString Why;
					In.Skeleton = MakeSkeletonFromBones(In.Mesh->Mesh, Why);
					if (!In.Skeleton)
					{
						Fail(FString::Printf(TEXT("The mesh on the %s input makes no skeleton. %s"), *In.Param.ToString(), *Why));
						return;
					}
					// Only its bones were needed.
					In.Mesh.Reset();
				}
			}
			// Running from here: StopMeshOps leaves it alone. On a worker, the exit wait
			// covers it and RunOps frees its bound ops.
			GPendingChains.Remove(AsShared());

			const bool bGameThread = BoundOps.ContainsByPredicate([](const TUniquePtr<FBoundMeshOp>& Bound) { return Bound->GetOp().bGameThread; });
			if (bGameThread)
			{
				const FString OpsError = RunOps();
				if (!OpsError.IsEmpty())
				{
					Fail(OpsError);
					return;
				}
				RunOnEditorTimer([Job = AsShared()]() { Job->Write(); }, [Job = AsShared()]() { Job->Fail(TEXT("No editor.")); });
				return;
			}

			// A thread of its own: an op chain can run for minutes, and on the shared
			// pool it would hold back the engine's other tasks. MaxRunningChains
			// bounds these threads.
			BeginMeshWork();
			AsyncThread([Job = AsShared().ToSharedPtr()]() mutable
			{
				const FString OpsError = Job->RunOps();
				// Hand this reference to the game thread, so the job is never
				// released (and destroyed) on a worker.
				AsyncTask(ENamedThreads::GameThread, [Job = MoveTemp(Job), OpsError]()
				{
					if (!OpsError.IsEmpty())
					{
						Job->Fail(OpsError);
						return;
					}
					RunOnEditorTimer([Job]() { Job->Write(); }, [Job]() { Job->Fail(TEXT("No editor.")); });
				});
				EndMeshWork();
			}, ChainStackSize);
		}

		/**
		 * A mesh input brings its own material slots (a boolean's tool mesh, an
		 * appended mesh). Just before its op runs, its material IDs move past
		 * every slot and ID the edited mesh has by then (an earlier op's
		 * primitive or remap included), and Write places its slots there, so its
		 * triangles keep their look. Slots no triangle ends up using (a transfer
		 * only reads its source mesh) are dropped in Write. Thread of RunOps;
		 * returns the error, empty on success.
		 */
		FString ShiftInputMaterialIds(const UDynamicMesh* Edited, int32 InputIndex)
		{
			FOpInput& In = OpInputs[InputIndex];
			auto MaxId = [](const UDynamicMesh* Mesh)
			{
				int32 Max = -1;
				Mesh->ProcessMesh([&Max](const UE::Geometry::FDynamicMesh3& M)
				{
					const UE::Geometry::FDynamicMeshMaterialAttribute* Ids = M.HasAttributes() ? M.Attributes()->GetMaterialID() : nullptr;
					for (const int32 Tid : M.TriangleIndicesItr())
					{
						Max = FMath::Max(Max, Ids ? Ids->GetValue(Tid) : 0);
					}
				});
				return Max;
			};
			// In 64 bits: an earlier op can have set any material ID the caller asked for.
			const int64 Offset = FMath::Max<int64>(NextFreeSlot, int64(MaxId(Edited)) + 1);
			const int64 Brought = FMath::Max<int64>(In.Mesh->Materials.Num(), int64(FMath::Max(MaxId(In.Mesh->Mesh), -1)) + 1);
			if (Offset + Brought > MAX_int32)
			{
				return FString::Printf(TEXT("The mesh already has material ID %lld, so the %s input's materials cannot be added after it."),
					Offset - 1, *In.Param.ToString());
			}
			In.Mesh->Mesh->EditMesh([Offset](UE::Geometry::FDynamicMesh3& M)
			{
				M.EnableAttributes();
				if (!M.Attributes()->HasMaterialID())
				{
					M.Attributes()->EnableMaterialID();
				}
				UE::Geometry::FDynamicMeshMaterialAttribute* Ids = M.Attributes()->GetMaterialID();
				for (const int32 Tid : M.TriangleIndicesItr())
				{
					Ids->SetValue(Tid, int32(Offset + FMath::Max(Ids->GetValue(Tid), 0)));
				}
			});
			MaterialMerges.Add({ int32(Offset), InputIndex });
			// The slot limit grows by the slots the input has, not by its largest ID
			// (one triangle with a huge ID would lift the limit for every other ID).
			InputSlots += In.Mesh->Materials.Num();
			NextFreeSlot = int32(Offset + Brought);
			return FString();
		}

		/** Grants this job's chain slot to the first waiting call without one, or frees it. */
		void ReleaseSlot()
		{
			if (!bHoldsSlot)
			{
				return;
			}
			bHoldsSlot = false;
			if (!GMeshOpsStopped.load())
			{
				for (const TSharedRef<FRunMeshOpsJob>& Next : GPendingChains)
				{
					if (!Next->bHoldsSlot)
					{
						Next->bHoldsSlot = true;
						// From the editor timer, as a new call starts: this can run inside a ticker.
						RunOnEditorTimer([Next]() { Next->Begin(); }, [Next]() { Next->Fail(TEXT("Mesh ops need a running editor.")); });
						return;
					}
				}
			}
			--GRunningChains;
		}

		/** Worker thread. Returns the error, empty on success. */
		FString RunOps()
		{
			// Freeing a bound op reads its UFunction's parameters, so free them here,
			// while the exit wait covers this thread. The job itself can outlive
			// engine shutdown in a game-thread task that never runs.
			ON_SCOPE_EXIT { BoundOps.Empty(); };
			UDynamicMesh* Mesh = Input->Mesh;
			BaseSlots = Input->Materials.Num();
			NextFreeSlot = BaseSlots;
			const double OpsStart = FPlatformTime::Seconds();
			for (int32 Index = 0; Index < BoundOps.Num(); ++Index)
			{
				if (MeshOpsStopping())
				{
					return TEXT("The editor is shutting down.");
				}
				FOpResult Result;
				Result.Id = BoundOps[Index]->GetOp().Id;
				Result.bOfInputMesh = BoundOps[Index]->GetOp().bQuery;
				for (int32 Earlier = 0; Earlier < Index; ++Earlier)
				{
					Result.bOfInputMesh &= BoundOps[Earlier]->GetOp().bQuery || BoundOps[Earlier]->GetOp().bMeshless;
				}
				TMap<FName, UObject*> Inputs;
				for (int32 InputIndex = 0; InputIndex < OpInputs.Num(); ++InputIndex)
				{
					const FOpInput& In = OpInputs[InputIndex];
					if (In.OpIndex == Index)
					{
						// A query's mesh inputs join no output, and keep their material IDs
						// (a comparison reads them). Only a skeleton input's bones are read.
						if (In.Mesh && !In.bSkeleton && !BoundOps[Index]->GetOp().bQuery)
						{
							const FString ShiftError = ShiftInputMaterialIds(Mesh, InputIndex);
							if (!ShiftError.IsEmpty())
							{
								return FString::Printf(TEXT("Op %d (%s): %s"), Index + 1, *Result.Id, *ShiftError);
							}
						}
						Inputs.Add(In.Param, In.bSelection ? static_cast<UObject*>(In.Selection.Get())
							: In.bTexture ? static_cast<UObject*>(In.Texture.Get())
							: In.bData ? static_cast<UObject*>(In.Data.Get())
							: In.bSkeleton ? static_cast<UObject*>(In.Skeleton.Get()) : static_cast<UObject*>(In.Mesh->Mesh.Get()));
					}
				}
				// Each repeat appends its input mesh again (AppendMeshRepeated): bound
				// the mesh it builds, counting what the chain has built so far, so a
				// chain of repeats cannot add up past it either.
				if (const TOptional<int32> Repeats = BoundOps[Index]->GetIntArg(TEXT("RepeatCount")))
				{
					int64 Built = 0;
					Mesh->ProcessMesh([&Built](const UE::Geometry::FDynamicMesh3& M) { Built = M.TriangleCount(); });
					for (const TPair<FName, UObject*>& Pair : Inputs)
					{
						if (const UDynamicMesh* Appended = Cast<UDynamicMesh>(Pair.Value))
						{
							int64 AppendedTriangles = 0;
							Appended->ProcessMesh([&AppendedTriangles](const UE::Geometry::FDynamicMesh3& M) { AppendedTriangles = M.TriangleCount(); });
							Built += AppendedTriangles * FMath::Max(*Repeats, 0);
						}
					}
					if (Built > MaxRepeatedTriangles)
					{
						return FString::Printf(TEXT("Op %d (%s): %d repeats would make a mesh of %lld triangles, over %lld."),
							Index + 1, *Result.Id, *Repeats, Built, MaxRepeatedTriangles);
					}
				}
				const double OpStart = FPlatformTime::Seconds();
				FString Error;
				// Only the last op writes other meshes (see Start): into the blanks, or as parts it makes.
				TArray<UDynamicMesh*> BlankMeshes;
				if (Index == BoundOps.Num() - 1)
				{
					for (UDynamicMesh* Blank : Blanks)
					{
						BlankMeshes.Add(Blank);
					}
				}
				TArray<UDynamicMesh*> Made;
				if (!BoundOps[Index]->Invoke(Mesh, Inputs, BlankMeshes, Debug, Made, &MadeSelection, Result.Outputs, Result.Data, Result.Warnings, Error))
				{
					return FString::Printf(TEXT("Op %d (%s) failed: %s"), Index + 1, *Result.Id, *Error);
				}
				for (UDynamicMesh* Written : Made)
				{
					SettleWrittenBones(Written, Mesh);
					const bool bPart = !BlankMeshes.Contains(Written);
					if (bPart)
					{
						// A list output's part: a new UObject, made on the game thread (bGameThread).
						check(IsInGameThread());
						Parts.Add(Written);
					}
					WrittenMeshes.Add(Written);
					WrittenIsPart.Add(bPart);
				}
				Result.Ms = MsSince(OpStart);
				OpResults.Add(MoveTemp(Result));
			}
			OpsMs = MsSince(OpsStart);

			// Drawn now, while the lists are the op's values (HoldData takes them).
			if (bDrawPreview)
			{
				DrawPreview();
			}

			// Each material ID used becomes a slot (gaps between them do not). The
			// mesh inputs' own slots count on top of the input's.
			const int32 SlotLimit = FMath::Max(BaseSlots + InputSlots, MaxMaterialSlots);
			auto CheckMaterialIds = [SlotLimit](const FMeshStats& Measured) -> FString
			{
				if (!Measured.UsedMaterialIds.IsEmpty() && Measured.UsedMaterialIds[0] < 0)
				{
					return FString::Printf(TEXT("The result has material ID %d. Material IDs cannot be negative."), Measured.UsedMaterialIds[0]);
				}
				if (Measured.UsedMaterialIds.Num() > SlotLimit)
				{
					return FString::Printf(TEXT("The result uses %d material IDs; at most %d."), Measured.UsedMaterialIds.Num(), SlotLimit);
				}
				return FString();
			};

			const FMeshOpDesc& Last = BoundOps.Last()->GetOp();
			// The last op made a selection: it is the result, and the mesh is as it was.
			if (Last.SelectionOutParam)
			{
				TArray<int32> Ids;
				Mesh->ProcessMesh([this, &Ids](const UE::Geometry::FDynamicMesh3& M) { MadeSelection.ConvertToMeshIndexArray(M, Ids); });
				SelectionHash = SelectionContentHash(MadeSelection.GetSelectionType(), MoveTemp(Ids), InputHash);
				bSelectionResult = true;
				return FString();
			}

			// Every op was a query or took no mesh: the values and lists they reported
			// are the result, and the mesh is as it was.
			if (!BoundOps.ContainsByPredicate([](const TUniquePtr<FBoundMeshOp>& Bound) { return !Bound->GetOp().bQuery && !Bound->GetOp().bMeshless; }))
			{
				bValuesResult = true;
				return FString();
			}

			// The last op wrote other meshes (a hull, a split's parts): they are the result.
			if (!Last.Outputs.IsEmpty())
			{
				if (WrittenMeshes.IsEmpty())
				{
					return FString::Printf(TEXT("%s made no mesh."), *Last.Id);
				}
				// Counted before the op ran too (see FBoundMeshOp::Invoke).
				if (WrittenMeshes.Num() > MaxWrittenMeshes)
				{
					return FString::Printf(TEXT("%s made %d meshes; at most %d."), *Last.Id, WrittenMeshes.Num(), MaxWrittenMeshes);
				}
				for (UDynamicMesh* Written : WrittenMeshes)
				{
					EnsureNormals(Written);
					const FMeshStats& Measured = WrittenStats.Add_GetRef(MeasureMesh(Written));
					if (Measured.Triangles == 0)
					{
						return FString::Printf(TEXT("%s made an empty mesh."), *Last.Id);
					}
					const FString IdError = CheckMaterialIds(Measured);
					if (!IdError.IsEmpty())
					{
						return IdError;
					}
				}
				return FString();
			}

			// Some ops (remeshing, voxel) drop the normals; without them the
			// result renders faceted in every viewer.
			EnsureNormals(Mesh);
			Stats = MeasureMesh(Mesh);
			// A .glb with no triangles has nothing to import again, and its skeletal
			// build would have no render data.
			if (Stats.Triangles == 0)
			{
				return TEXT("The result is an empty mesh.");
			}
			return CheckMaterialIds(Stats);
		}

		/** Draws the lists the last op made (BuildDataPreview) into Drawing. Thread of RunOps. */
		void DrawPreview()
		{
			const FMeshOpDesc& Last = BoundOps.Last()->GetOp();
			TArray<FPreviewList> Lists;
			for (const TPair<FName, FMeshDataValue>& Made : OpResults.Last().Data)
			{
				const FMeshOpDesc::FDataOutput* Out = Last.DataOutputs.FindByPredicate([&Made](const FMeshOpDesc::FDataOutput& D) { return D.Param->GetFName() == Made.Key; });
				if (Out)
				{
					Lists.Add({ &Made.Value, Out->Type });
				}
			}
			bPreviewDrawn = BuildDataPreview(Lists, Drawing);
			if (bPreviewDrawn)
			{
				PreviewWarnings.Append(Drawing.Warnings);
			}
			else
			{
				PreviewWarnings.Add(FString::Printf(TEXT("No preview: the lists the op made are empty, or their points are not finite or past %g."), MaxDataMagnitude));
			}
		}

		/**
		 * Writes the preview, when one was drawn, then calls Then. Each color is a
		 * glTF material of its own: a base color every viewer shows, unlike vertex
		 * colors. A preview that cannot be written is a warning: the lists are the
		 * result. Game thread.
		 */
		void WritePreview(TFunction<void()> Then)
		{
			if (!bPreviewDrawn)
			{
				Then();
				return;
			}
			// From the editor timer: WriteMeshOutput runs outside any ticker, and this can follow another write.
			RunOnEditorTimer([Self = AsShared(), Then]()
			{
				if (Self->bFinished)
				{
					return;
				}
				Self->PreviewMesh = NewObject<UDynamicMesh>(GetTransientPackage(), NAME_None, RF_Transient);
				Self->PreviewMesh->SetMesh(MoveTemp(Self->Drawing.Mesh));
				TArray<FName> SlotNames;
				for (int32 Index = 0; Index < Self->Drawing.Colors.Num(); ++Index)
				{
					const FString SlotName = FString::Printf(TEXT("Preview_%d"), Index);
					UMaterialInstanceConstant* Material = NewGltfMaterial(SlotName);
					if (Material)
					{
						FGLTFProxyMaterialUtilities::SetParameterValue(Material, FHashedMaterialParameterInfo(FName(TEXT("Base Color Factor"))), Self->Drawing.Colors[Index]);
					}
					Self->PreviewMaterials.Add(Material);
					SlotNames.Add(FName(*SlotName));
				}
				const double PreviewStart = FPlatformTime::Seconds();
				WriteMeshOutput(Self->PreviewMesh, Self->PreviewMaterials, SlotNames, Self->OutBase + TEXT("_preview"), Self->Debug,
					[Self, Then, PreviewStart](const FString& Error, const FMeshOutput& Output)
				{
					if (Error.IsEmpty())
					{
						Self->PreviewFile = FWrittenFile{ Output, MeasureMesh(Self->PreviewMesh), Self->PreviewMaterials.Num() };
						Self->PreviewMs = MsSince(PreviewStart);
					}
					else
					{
						Self->PreviewWarnings.Add(TEXT("Could not write the preview: ") + Error);
					}
					Then();
				});
			}, [Self = AsShared()]() { Self->Fail(TEXT("No editor.")); });
		}

		/** The preview's entry ({path, sidecarPath, stats, turned}), warnings and time, on a reply. */
		void AddPreview(FJsonDomBuilder::FObject& Result, FJsonDomBuilder::FObject& Timings, TArray<FString>& Warnings) const
		{
			for (const FString& Warning : PreviewWarnings)
			{
				Warnings.AddUnique(Warning);
			}
			if (!PreviewFile)
			{
				return;
			}
			for (const FString& Warning : PreviewFile->Output.Warnings)
			{
				Warnings.AddUnique(Warning);
			}
			FJsonDomBuilder::FObject Entry = FileEntryJson(*PreviewFile);
			Entry.Set(TEXT("turned"), Drawing.bTurned);
			Result.Set(TEXT("preview"), Entry);
			Timings.Set(TEXT("previewMs"), FMath::RoundToInt(PreviewMs));
		}

		/** Game thread, outside any ticker. */
		void Write()
		{
			// Failed meanwhile (the editor stopping): nothing to write or hold.
			if (bFinished)
			{
				return;
			}
			if (bSelectionResult)
			{
				// Held in the editor for the caller's scope (ReleaseExecutionScope, or
				// the registry's idle expiry), so a later call can take it by path.
				// Named uniquely, not by the session's counter: a path a client kept from
				// an earlier editor session must never name a different live selection.
				const FName HeldName(*(FString(HeldSelectionPrefix + 1) + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
				UUnrealCanvasMeshSelection* Held = NewObject<UUnrealCanvasMeshSelection>(GetTransientPackage(), HeldName, RF_Transient);
				Held->Selection = MadeSelection;
				Held->MeshHash = InputHash.ToLower();
				Held->Source = Input->Source;
				Held->ContentHash = SelectionHash;
				if (ScopeId.IsEmpty())
				{
					ScopeId = TEXT("RunMeshOps-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
				}
				UObject* const HeldObject = Held;
				UE::UnrealCanvasBridge::FUnrealCanvasObjectScopeRegistry::Get().Retain(ScopeId, MakeArrayView(&HeldObject, 1));
				SucceedWithoutFile(Held);
				return;
			}
			if (bValuesResult)
			{
				WritePreview([Self = AsShared()]() { Self->SucceedWithoutFile(nullptr); });
				return;
			}
			if (!WrittenMeshes.IsEmpty())
			{
				// Sized once: WriteMeshOutput reads a mesh's slot lists until it is done.
				WrittenMaterials.SetNum(WrittenMeshes.Num());
				WrittenSlotNames.SetNum(WrittenMeshes.Num());
				WriteWritten(0);
				return;
			}
			AssembleMaterialSlots(Input->Mesh, Stats.UsedMaterialIds, /*bInputMaterials*/ true, Input->Materials, Input->SlotNames);
			WriteMeshOutput(Input->Mesh, Input->Materials, Input->SlotNames, OutBase, Debug,
				[Self = AsShared()](const FString& Error, const FMeshOutput& Output)
			{
				if (!Error.IsEmpty())
				{
					Self->Fail(Error);
					return;
				}
				Self->WrittenFiles.Add({ Output, Self->Stats, Self->Input->Materials.Num() });
				Self->WritePreview([Self]() { Self->Succeed(Self->WrittenFiles); });
			});
		}

		/** Writes the meshes the last op wrote, one at a time, each from the editor
		 *  timer (WriteMeshOutput runs outside any ticker), then succeeds. Game thread. */
		void WriteWritten(int32 Index)
		{
			if (bFinished)
			{
				return;
			}
			if (Index == WrittenMeshes.Num())
			{
				WritePreview([Self = AsShared()]() { Self->Succeed(Self->WrittenFiles); });
				return;
			}
			const FMeshStats& Measured = WrittenStats[Index];
			// A split's part is a piece of the input and keeps its materials. A single
			// written mesh (a hull, a UV layout) is new geometry, whatever material IDs
			// it was given: glTF's default material.
			AssembleMaterialSlots(WrittenMeshes[Index], Measured.UsedMaterialIds, WrittenIsPart[Index],
				WrittenMaterials[Index], WrittenSlotNames[Index]);
			const FString Base = WrittenMeshes.Num() == 1 ? OutBase : FString::Printf(TEXT("%s_%d"), *OutBase, Index + 1);
			WriteMeshOutput(WrittenMeshes[Index], WrittenMaterials[Index], WrittenSlotNames[Index], Base, Debug,
				[Self = AsShared(), Index](const FString& Error, const FMeshOutput& Output)
			{
				if (!Error.IsEmpty())
				{
					Self->Fail(Error);
					return;
				}
				Self->WrittenFiles.Add({ Output, Self->WrittenStats[Index], Self->WrittenMaterials[Index].Num() });
				RunOnEditorTimer([Self, Index]() { Self->WriteWritten(Index + 1); }, [Self]() { Self->Fail(TEXT("No editor.")); });
			});
		}

		/**
		 * The material slots of Mesh, an output: one per material ID its
		 * triangles use (UsedIds), in ID order, and the IDs renumbered to match.
		 * An ID below the input's slot count keeps the input's material; one a
		 * mesh input was moved to (see ShiftInputMaterialIds) gets that input's;
		 * any other (a primitive's material ID, a remap, any at all with no input
		 * mesh) gets a glTF material of its own, since primitives with no material
		 * would merge into one slot when the .glb is imported again. Without
		 * bInputMaterials (new geometry, such as a hull) every ID gets glTF's
		 * default. A slot with no material, or with the
		 * WorldGrid default the import gives a glTF primitive without one, gets
		 * glTF's default too (it exports as no material, not as a baked grid
		 * texture). Slots that end up with the same material merge, as the glTF
		 * export would merge them. The result is the slot list the .glb comes
		 * back with, which the sidecar records too. Game thread.
		 */
		void AssembleMaterialSlots(UDynamicMesh* Mesh, const TArray<int32>& UsedIds, bool bInputMaterials,
			TArray<TObjectPtr<UMaterialInterface>>& OutMaterials, TArray<FName>& OutSlotNames)
		{
			UMaterialInterface* GltfDefault = FGLTFProxyMaterialUtilities::GetBaseMaterial(EGLTFJsonShadingModel::Default);
			const UMaterialInterface* EngineDefault = UMaterial::GetDefaultMaterial(MD_Surface);
			TArray<TObjectPtr<UMaterialInterface>> Materials;
			TArray<FName> SlotNames;
			TMap<int32, int32> Remap;
			bool bRenumbered = false;

			auto UniqueSlotName = [&SlotNames](const FString& Base)
			{
				// Room for the suffix: an FName of NAME_SIZE characters is a fatal check.
				const FString Clamped = Base.Left(NAME_SIZE - 16);
				FName Name(*Clamped);
				for (int32 Suffix = 2; SlotNames.Contains(Name); ++Suffix)
				{
					Name = FName(*FString::Printf(TEXT("%s_%d"), *Clamped, Suffix));
				}
				return Name;
			};

			for (const int32 Id : UsedIds)
			{
				UMaterialInterface* Material = nullptr;
				FString Name;
				bool bNew = true;
				if (!bInputMaterials)
				{
					Name = TEXT("Material");
					bNew = false;
				}
				else if (Id < Input->Materials.Num())
				{
					Material = Input->Materials[Id];
					Name = Input->SlotNames.IsValidIndex(Id) ? Input->SlotNames[Id].ToString() : FString::Printf(TEXT("Material_%d"), Id);
					bNew = false;
				}
				else
				{
					for (const FMaterialMerge& Merge : MaterialMerges)
					{
						const FOpInput& In = OpInputs[Merge.InputIndex];
						const int32 Local = Id - Merge.Offset;
						if (Local >= 0 && Local < In.Mesh->Materials.Num())
						{
							Material = In.Mesh->Materials[Local];
							Name = In.Mesh->SlotNames.IsValidIndex(Local) ? In.Mesh->SlotNames[Local].ToString() : FString(TEXT("Material"));
							bNew = false;
							break;
						}
					}
				}
				if (bNew)
				{
					Name = FString::Printf(TEXT("Material_%d"), Materials.Num());
					Material = NewGltfMaterial(Name);
				}
				else if (GltfDefault && (!Material || Material == EngineDefault))
				{
					Material = GltfDefault;
				}

				int32 Slot = Materials.IndexOfByKey(Material);
				if (Slot == INDEX_NONE)
				{
					Slot = Materials.Add(Material);
					SlotNames.Add(UniqueSlotName(Name));
				}
				Remap.Add(Id, Slot);
				bRenumbered |= Slot != Id;
			}

			if (bRenumbered)
			{
				Mesh->EditMesh([&Remap](UE::Geometry::FDynamicMesh3& M)
				{
					M.EnableAttributes();
					if (!M.Attributes()->HasMaterialID())
					{
						M.Attributes()->EnableMaterialID();
					}
					UE::Geometry::FDynamicMeshMaterialAttribute* Ids = M.Attributes()->GetMaterialID();
					for (const int32 Tid : M.TriangleIndicesItr())
					{
						const int32* Slot = Remap.Find(Ids->GetValue(Tid));
						Ids->SetValue(Tid, Slot ? *Slot : 0);
					}
				});
			}
			OutMaterials = MoveTemp(Materials);
			OutSlotNames = MoveTemp(SlotNames);
		}

		/**
		 * Holds the lists the ops made in the editor for the caller's scope
		 * (ReleaseExecutionScope, or the registry's idle expiry), as a selection is,
		 * so a later call can take them by path. A list of a mesh is of the mesh the
		 * call read, when only queries and meshless ops ran before. Game thread.
		 */
		void HoldData()
		{
			TArray<UObject*> ToRetain;
			for (FOpResult& Result : OpResults)
			{
				for (TPair<FName, FMeshDataValue>& Made : Result.Data)
				{
					UUnrealCanvasMeshData* Held = MakeHeldData(MoveTemp(Made.Value), Result.bOfInputMesh ? InputHash.ToLower() : FString());
					Result.Held.Emplace(Made.Key, Held);
					HeldLists.Add(Held);
					ToRetain.Add(Held);
				}
				Result.Data.Empty();
			}
			if (ToRetain.IsEmpty())
			{
				return;
			}
			if (ScopeId.IsEmpty())
			{
				ScopeId = TEXT("RunMeshOps-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			}
			UE::UnrealCanvasBridge::FUnrealCanvasObjectScopeRegistry::Get().Retain(ScopeId, ToRetain);
		}

		/** Whether an op made lists the reply returns (held, with a scope). */
		bool HoldsData() const
		{
			return OpResults.ContainsByPredicate([](const FOpResult& R) { return !R.Held.IsEmpty(); });
		}

		/** Each op's id, time, reported values, lists and warnings, for the reply. */
		FJsonDomBuilder::FArray OpsJson() const
		{
			FJsonDomBuilder::FArray Ops;
			for (const FOpResult& R : OpResults)
			{
				FJsonDomBuilder::FObject Op;
				Op.Set(TEXT("id"), R.Id);
				Op.Set(TEXT("ms"), FMath::RoundToInt(R.Ms));
				Op.Set(TEXT("outputs"), R.Outputs);
				TArray<FString> Warnings = R.Warnings;
				if (R.Held.Num() > 0)
				{
					FJsonDomBuilder::FObject Data;
					for (const TPair<FName, UUnrealCanvasMeshData*>& Held : R.Held)
					{
						const FMeshDataValue& Value = Held.Value->Value;
						FJsonDomBuilder::FObject Entry;
						Entry.Set(TEXT("path"), Held.Value->GetPathName());
						Entry.Set(TEXT("hash"), Held.Value->ContentHash);
						Entry.Set(TEXT("kind"), DataKindName(Value.Kind));
						Entry.Set(TEXT("count"), Value.Num());
						if (Value.Kind == EUnrealCanvasMeshDataKind::Vector2 || Value.Kind == EUnrealCanvasMeshDataKind::Vector3)
						{
							Entry.Set(TEXT("closed"), Value.bClosed);
						}
						if (Value.Kind == EUnrealCanvasMeshDataKind::Index)
						{
							Entry.Set(TEXT("indexType"), StaticEnum<EGeometryScriptIndexType>()->GetNameStringByValue(int64(Value.IndexType)));
						}
						if (!Held.Value->MeshHash.IsEmpty())
						{
							Entry.Set(TEXT("meshHash"), Held.Value->MeshHash);
						}
						if (Value.NumPoints() <= MaxReplyItems)
						{
							bool bNonFinite = false;
							Entry.Set(TEXT("items"), DataToJson(Value, bNonFinite));
							if (bNonFinite)
							{
								Warnings.Add(FString::Printf(TEXT("The %s list has numbers that are infinite or not a number, which are null here."), *Held.Key.ToString()));
							}
						}
						Data.Set(Held.Key.ToString(), Entry);
					}
					Op.Set(TEXT("data"), Data);
				}
				if (Warnings.Num() > 0)
				{
					Op.Set(TEXT("warnings"), JsonStringArray(Warnings));
				}
				Ops.Add(Op);
			}
			return Ops;
		}

		/** The reply's timings up to the ops; a reply that wrote files adds its own. */
		FJsonDomBuilder::FObject TimingsJson() const
		{
			FJsonDomBuilder::FObject Timings;
			Timings.Set(TEXT("waitMs"), FMath::RoundToInt((BeginSeconds - StartSeconds) * 1000.0));
			Timings.Set(TEXT("resolveMs"), FMath::RoundToInt(ResolveMs));
			Timings.Set(TEXT("opsMs"), FMath::RoundToInt(OpsMs));
			return Timings;
		}

		/** The reply for a call that wrote no file: its last op made a selection
		 *  (Held, whose path it returns), or every op was a query or meshless (Held
		 *  null), whose values and lists are in its ops. */
		void SucceedWithoutFile(const UUnrealCanvasMeshSelection* Held)
		{
			// Held only now the call succeeds: a failed one leaves nothing in a scope.
			HoldData();
			// The call's run folder stays empty, unless it has the preview: remove it rather than leave it to the prune.
			if (!PreviewFile)
			{
				IFileManager::Get().DeleteDirectory(*FPaths::GetPath(OutBase), /*RequireExists*/ false, /*Tree*/ false);
			}
			FJsonDomBuilder::FObject Timings = TimingsJson();
			Timings.Set(TEXT("totalMs"), FMath::RoundToInt(MsSince(StartSeconds)));

			FJsonDomBuilder::FObject Result;
			Result.Set(TEXT("success"), true);
			TArray<FString> Warnings = Input->Warnings;
			AddPreview(Result, Timings, Warnings);
			if (Held)
			{
				FJsonDomBuilder::FObject Selection;
				Selection.Set(TEXT("path"), Held->GetPathName());
				Selection.Set(TEXT("hash"), Held->ContentHash);
				Selection.Set(TEXT("type"), StaticEnum<EGeometryScriptMeshSelectionType>()->GetNameStringByValue(int64(Held->Selection.GetSelectionType())));
				Selection.Set(TEXT("count"), Held->Selection.GetNumSelected());
				Selection.Set(TEXT("meshHash"), Held->MeshHash);
				Result.Set(TEXT("selection"), Selection);
			}
			if (Held || HoldsData())
			{
				Result.Set(TEXT("scopeId"), ScopeId);
			}
			Result.Set(TEXT("inputSource"), Input->Source);
			Result.Set(TEXT("ops"), OpsJson());
			if (Warnings.Num() > 0)
			{
				Result.Set(TEXT("warnings"), JsonStringArray(Warnings));
			}
			Result.Set(TEXT("timings"), Timings);
			Finish(MakeTextResult(Private::SerializeJson(Result)));
		}

		/** Files: every .glb the call wrote, the output or the last op's meshes. */
		void Succeed(const TArray<FWrittenFile>& Files)
		{
			check(!Files.IsEmpty());
			HoldData();

			FJsonDomBuilder::FObject Timings = TimingsJson();
			double BuildMs = 0.0;
			double ExportMs = 0.0;
			TArray<FString> Warnings = Input->Warnings;
			FJsonDomBuilder::FArray Meshes;
			for (const FWrittenFile& File : Files)
			{
				BuildMs += File.Output.BuildMs;
				ExportMs += File.Output.ExportMs;
				for (const FString& Warning : File.Output.Warnings)
				{
					Warnings.AddUnique(Warning);
				}
				Meshes.Add(FileEntryJson(File));
			}
			Timings.Set(TEXT("buildMs"), FMath::RoundToInt(BuildMs));
			Timings.Set(TEXT("exportMs"), FMath::RoundToInt(ExportMs));
			Timings.Set(TEXT("totalMs"), FMath::RoundToInt(MsSince(StartSeconds)));

			// path, sidecarPath and stats are the first file's, as for a call that writes one.
			const FWrittenFile& First = Files[0];
			FJsonDomBuilder::FObject Result;
			Result.Set(TEXT("success"), true);
			Result.Set(TEXT("path"), ForwardSlashes(First.Output.GlbPath));
			if (!First.Output.SidecarPath.IsEmpty())
			{
				Result.Set(TEXT("sidecarPath"), ForwardSlashes(First.Output.SidecarPath));
			}
			Result.Set(TEXT("meshes"), Meshes);
			Result.Set(TEXT("inputSource"), Input->Source);
			Result.Set(TEXT("stats"), StatsJson(First.Stats, First.Materials));
			AddPreview(Result, Timings, Warnings);
			if (HoldsData())
			{
				Result.Set(TEXT("scopeId"), ScopeId);
			}
			Result.Set(TEXT("ops"), OpsJson());
			if (Warnings.Num() > 0)
			{
				Result.Set(TEXT("warnings"), JsonStringArray(Warnings));
			}
			Result.Set(TEXT("timings"), Timings);
			Finish(MakeTextResult(Private::SerializeJson(Result)));
		}

		void Finish(const FModelContextProtocolToolResult& Result)
		{
			check(IsInGameThread());
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			if (Input)
			{
				Input->Cancel();
			}
			for (FOpInput& In : OpInputs)
			{
				if (In.Mesh)
				{
					In.Mesh->Cancel();
				}
			}
			GPendingChains.Remove(AsShared());
			// Finish never runs while RunOps does: before the worker starts, or after it ends.
			BoundOps.Empty();
			ReleaseSlot();
			OnComplete(Result);
		}

		TArray<TUniquePtr<FBoundMeshOp>> BoundOps;
		TSharedPtr<FMeshLoad> Input;
		/** Every op's inputs, in op order. */
		TArray<FOpInput> OpInputs;
		/** Mesh loads (the input's and the mesh inputs') still running. */
		int32 PendingLoads = 0;
		/** Where each mesh input's material slots go in the output (ShiftInputMaterialIds). */
		struct FMaterialMerge
		{
			int32 Offset = 0;
			int32 InputIndex = INDEX_NONE;
		};
		TArray<FMaterialMerge> MaterialMerges;
		/** The first output slot no input or mesh input has claimed yet, while the ops run. */
		int32 NextFreeSlot = 0;
		/** Material slots the mesh inputs have, in total. */
		int32 InputSlots = 0;
		TObjectPtr<UGeometryScriptDebug> Debug;
		TArray<FOpResult> OpResults;
		/** The selection the last op made (a selection library op), and its content hash. */
		FGeometryScriptMeshSelection MadeSelection;
		FString SelectionHash;
		bool bSelectionResult = false;
		/** Every op was a query or meshless: the call writes no file, and its result is the values and lists they reported. */
		bool bValuesResult = false;
		/** The lists the call holds for its scope (HoldData). Game thread only. */
		TArray<TObjectPtr<UUnrealCanvasMeshData>> HeldLists;
		/** The output's, when the last op writes no other meshes. */
		FMeshStats Stats;
		/** Blank meshes the last op writes into (a hull's), made on the game thread. */
		TArray<TObjectPtr<UDynamicMesh>> Blanks;
		/** The meshes a list output made (a split's parts). Added on the game thread only. */
		TArray<TObjectPtr<UDynamicMesh>> Parts;
		/** Every mesh the last op wrote, in order: blanks it filled and parts it made. Kept by Blanks and Parts. */
		TArray<UDynamicMesh*> WrittenMeshes;
		/** Per written mesh: a split's part (a piece of the input), not a mesh written into a blank. */
		TArray<bool> WrittenIsPart;
		TArray<FMeshStats> WrittenStats;
		/** Each written mesh's material slots (AssembleMaterialSlots), set on the game thread in Write. */
		TArray<TArray<TObjectPtr<UMaterialInterface>>> WrittenMaterials;
		TArray<TArray<FName>> WrittenSlotNames;
		/** Every .glb written as the result: the output, or the meshes the last op wrote. */
		TArray<FWrittenFile> WrittenFiles;
		/** bPreview, and the last op makes lists a preview draws: RunOps draws them. */
		bool bDrawPreview = false;
		/** The drawing (RunOps), when it has something drawn (bPreviewDrawn). Its mesh moves into PreviewMesh to be written. */
		FDataPreview Drawing;
		bool bPreviewDrawn = false;
		/** What the reply says of the preview: how much it draws, or why there is none. */
		TArray<FString> PreviewWarnings;
		/** The drawing as the mesh WritePreview writes, made on the game thread. */
		TObjectPtr<UDynamicMesh> PreviewMesh;
		/** Its materials, one per color, made on the game thread; and its .glb, once written. */
		TArray<TObjectPtr<UMaterialInterface>> PreviewMaterials;
		TOptional<FWrittenFile> PreviewFile;
		double PreviewMs = 0.0;
		/** The input's material slot count, as loaded. */
		int32 BaseSlots = 0;
		double StartSeconds = 0.0;
		double BeginSeconds = 0.0;
		double ResolveMs = 0.0;
		double OpsMs = 0.0;
		bool bFinished = false;
		bool bHoldsSlot = false;
	};
}

void StopMeshOps()
{
	check(IsInGameThread());
	GMeshOpsStopped = true;
	// A copy: failing a call takes it out of GPendingChains.
	const TArray<TSharedRef<FRunMeshOpsJob>> Pending = GPendingChains;
	for (const TSharedRef<FRunMeshOpsJob>& Job : Pending)
	{
		Job->Fail(TEXT("The editor is shutting down."));
	}
}
}

// ---------------------------------------------------------------------------
// ListMeshOps
// ---------------------------------------------------------------------------
FString FUnrealCanvasListMeshOpsTool::GetDescription() const
{
	return TEXT("Lists the mesh operations RunMeshOps accepts: GeometryScript functions that edit one mesh "
		"(primitives, UV generation, remeshing, simplification, normals, repair, subdivision, voxel, deformation, "
		"modeling, booleans, transforms, vertex colors, material IDs, PolyGroups, sculpt layers, bone weights) or read it (queries: "
		"bounds, counts, areas, comparisons). Each op has an id "
		"(\"<Library>.<Function>\"), a library group, a label, a description, and params with dotted names "
		"(\"Options.MaxIterations\", \"Transform.Rotation\"), a type (boolean, integer, number, enum, string, "
		"vector3, vector2; rotations are pitch, yaw, roll in degrees, named in 'components'), a default, and min/max "
		"or enum options. createsGeometry marks ops that can run with no input mesh; sidecarOnly marks ops that work "
		"on data a .glb does not carry (PolyGroups, sculpt layers). 'inputs' lists the meshes and images an op reads "
		"besides the one it edits ({name, label, type: mesh or image}; a boolean's tool mesh, a displacement map). An input "
		"of type skeleton takes a rigged mesh, whose bones are the skeleton (the bones ComputeSmoothBoneWeights binds to). "
		"'writes' lists the meshes an op writes besides the one it reads ({name, label, list}; a hull, or a split's "
		"parts as a list): RunMeshOps returns those instead. An input of type selection (optional: true when an "
		"empty one means the whole mesh) is a selection an earlier call made; 'selects' ({name, label}) marks an op "
		"whose result is a selection (the Selection library). 'outputs' names the values an op reports, as RunMeshOps "
		"returns them in its ops[].outputs; 'values' types each of their leaves by dotted name, as params are "
		"({name, label, group, type, description, components, enum, enumLabels, list}; ReturnValue is a returned value, and a list is an array, "
		"for an op that writes a list of meshes one item per mesh). 'query' marks an op that only reads the mesh: "
		"its values are its result. An input of type data is a list ({kind}: vector2, vector3, transform, index, scalar, "
		"color, triangle, pair or polygons; optional: true when it may be left out; path: true for a path whose ends may "
		"join, which inline items set with closed), and 'data' ({name, label, kind}) "
		"names the lists an op makes: points, paths, polygons, per-vertex values. 'meshless' marks an op that takes no "
		"mesh, only lists and values (the Lists, List Math, Paths, Polygon, Polygon Lists and Point Sets libraries, and a few "
		"elsewhere such as Deform.ComputePerlinNoise). "
		"Pass 'library' to list one group.");
}

TSharedPtr<FJsonObject> FUnrealCanvasListMeshOpsTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::MeshOps;
	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("library"), JsonStringProperty(TEXT("Optional library group to list, e.g. \"UVs\" or \"Remeshing\".")));
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasListMeshOpsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using namespace UE::UnrealCanvasBridge::MeshOps;
	FString Library;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("library"), Library);
	}

	FJsonDomBuilder::FArray Ops;
	for (const FMeshOpDesc& Op : GetMeshOps())
	{
		if (Library.IsEmpty() || Op.Library == Library)
		{
			Ops.Add(DescribeMeshOp(Op));
		}
	}
	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("version"), 1);
	Result.Set(TEXT("ops"), Ops);
	return MakeTextResult(UE::UnrealCanvasBridge::Private::SerializeJson(Result));
}

// ---------------------------------------------------------------------------
// RunMeshOps
// ---------------------------------------------------------------------------
FString FUnrealCanvasRunMeshOpsTool::GetDescription() const
{
	return TEXT("Runs an ordered list of mesh ops (ids from ListMeshOps) on a .glb in Unreal Canvas storage and writes "
		"the result as a .glb. Without inputPath the ops start from an empty mesh, which only a first op marked "
		"createsGeometry accepts, or meshless ops. An op's mesh, image, skeleton, selection and list inputs go in its 'inputs'; a mesh input's materials join the output's. "
		"An op that writes other meshes (its 'writes': a hull, a split's parts) must be the last op, and the result is "
		"those meshes, one .glb each, at most 64. Ops that read an image or make a mesh per part run on the game thread, "
		"alone. An op that makes a selection (its 'selects') must be the only op; the reply is then "
		"{success, selection{path, hash, type, count, meshHash}, scopeId, inputSource, ops, timings}: 'path' is a "
		"UUnrealCanvasMeshSelection held until ReleaseExecutionScope(scopeId), passed to a later call as {\"selection\": path}. "
		"An op that takes a selection must come before any op that changes the mesh, on the mesh the selection was made "
		"on, read the same way. A query (its 'query') leaves the mesh as it was and may run anywhere: it reads the mesh "
		"as the ops before it left it, before the result gets normals and compacted material IDs for the .glb. A call "
		"whose ops are all queries writes no file, and the reply is {success, inputSource, ops, timings}. "
		"A lossless .dynmesh sidecar is kept per output GLB, keyed by its content, so "
		"passing that GLB to a later call starts from the exact mesh. A skinned .glb loads with its bones and bone weights "
		"(up to 4 per vertex: Unreal's glTF import reads one joint set), and a result that has both is written as a skinned "
		".glb (ops that rebuild the mesh, such as voxel ops, drop the weights; BoneWeights.TransferBoneWeightsFromMesh puts "
		"them back from the original). BoneWeights.ComputeSmoothBoneWeights skins a mesh to the bones of the rigged mesh "
		"passed as its Skeleton input; passing the edited mesh itself rebinds it to its own bones. "
		"A list input (type data) takes {\"data\": <path>}, a list an earlier call returned, or {\"items\": [...]}: "
		"[[x, y], ...] for vector2, [[x, y, z], ...] for vector3, [{Rotation, Translation, Scale3D}, ...] for transform, "
		"numbers for index and scalar, [[r, g, b, a], ...] for color, [[a, b, c], ...] for triangle, [[a, b], ...] for pair, "
		"[{outer: [[x, y], ...], holes: [[[x, y], ...]]}, ...] for polygons, with indexType (Any, Triangle, Edge, Vertex, MaterialID, "
		"PolygroupID) for an index list and closed for a path when they matter; at most 100000 items (for polygons, points), numbers finite and at most "
		"1e7 in size. A list one item per vertex (positions, colors, normals) has one per vertex ID, and the mesh's IDs "
		"depend on how it was read, as a selection's do. An op that makes lists (its 'data') must be the last op, and its "
		"reply entry has data{<name>: {path, hash, kind, count, closed, indexType, meshHash, items}} (items when there are "
		"at most 64, points for polygons), each list held until ReleaseExecutionScope(scopeId) like a selection. A call of meshless ops needs "
		"no inputPath; a call of only queries and meshless ops writes no file. With preview: true, a call whose last op makes points, "
		"paths, polygons or transforms also writes a .glb that draws them, returned as preview{path, sidecarPath, stats, turned}: points as "
		"small markers, paths as thin tubes, polygons filled on both sides and outlined, transforms as short X, Y and Z axes (red, "
		"green, blue), a color per list, long lists in part (a warning says how much, or why there is no preview). A flat drawing "
		"(2D points, polygons, a path in a plane) is turned to face the front (+Y), its first axis to the right and its second up, "
		"so a viewer framing from the front sees it face on (turned: true), and no longer lines up with the mesh its lists came from. "
		"Returns JSON: {success, path, sidecarPath, meshes[{path, sidecarPath, stats}], inputSource, "
		"stats{triangles, vertices, uvChannels, materials}, ops[{id, ms, outputs, data, warnings}], preview, scopeId, warnings, timings}; "
		"'meshes' lists every .glb written, and path, sidecarPath and stats are the first one's. Ops run on a worker thread.");
}

TSharedPtr<FJsonObject> FUnrealCanvasRunMeshOpsTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::MeshOps;
	FJsonDomBuilder::FObject OpItem;
	{
		FJsonDomBuilder::FObject ItemProps;
		ItemProps.Set(TEXT("op"), JsonStringProperty(TEXT("Op id from ListMeshOps, e.g. \"UVs.AutoGenerateXAtlasMeshUVs\".")));
		FJsonDomBuilder::FObject ArgsProp;
		ArgsProp.Set(TEXT("type"), TEXT("object"));
		ArgsProp.Set(TEXT("description"), TEXT("Parameter values by dotted name. Omitted parameters keep their defaults."));
		ItemProps.Set(TEXT("args"), ArgsProp);
		FJsonDomBuilder::FObject InputsProp;
		InputsProp.Set(TEXT("type"), TEXT("object"));
		InputsProp.Set(TEXT("description"), TEXT("The op's mesh, image, skeleton, selection and list inputs (its 'inputs' in ListMeshOps), by name: "
			"{\"ToolMesh\": {\"path\": ..., \"hash\": ...}}, a file in Unreal Canvas storage and its SHA-256 (for a skeleton, a rigged "
			"mesh), "
			"{\"Selection\": {\"selection\": <path>}}, the path of a selection an earlier call returned, or for a list "
			"{\"PolygonVertices\": {\"data\": <path>}} (a list an earlier call returned) or {\"items\": [...]}. Every input the op "
			"lists is required unless marked optional."));
		ItemProps.Set(TEXT("inputs"), InputsProp);
		FJsonDomBuilder::FArray ItemRequired;
		ItemRequired.Add(TEXT("op"));
		OpItem.Set(TEXT("type"), TEXT("object"));
		OpItem.Set(TEXT("properties"), ItemProps);
		OpItem.Set(TEXT("required"), ItemRequired);
	}
	FJsonDomBuilder::FObject OpsProp;
	OpsProp.Set(TEXT("type"), TEXT("array"));
	OpsProp.Set(TEXT("items"), OpItem);
	OpsProp.Set(TEXT("maxItems"), MaxOpsPerCall);
	OpsProp.Set(TEXT("description"), TEXT("Ops to run, in order."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("inputPath"), JsonStringProperty(TEXT("Absolute path of the input .glb inside Unreal Canvas storage. Omit it to start from an empty mesh (the first op on a mesh must be createsGeometry; meshless ops need none).")));
	Properties.Set(TEXT("inputHash"), JsonStringProperty(TEXT("SHA-256 of the input .glb (the Unreal Canvas blob-store hash). Required with inputPath.")));
	Properties.Set(TEXT("ops"), OpsProp);
	Properties.Set(TEXT("outputName"), JsonStringProperty(TEXT("Optional output file name without extension. The file goes in a new folder under <ProjectSaved>/UnrealCanvasMeshOps.")));
	Properties.Set(TEXT("scopeId"), JsonStringProperty(TEXT("Optional id that holds the selection or lists the call makes until ReleaseExecutionScope(scopeId) (or about 2 h idle). Without it the call makes one up and returns it.")));
	{
		FJsonDomBuilder::FObject Preview;
		Preview.Set(TEXT("type"), TEXT("boolean"));
		Preview.Set(TEXT("description"), TEXT("Also write a .glb that draws the points, paths, polygons and transforms the last op makes, returned as preview{path, sidecarPath, stats, turned}."));
		Properties.Set(TEXT("preview"), Preview);
	}

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("ops"));

	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), Required);
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasRunMeshOpsTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::MeshOps;
	TSharedRef<FRunMeshOpsJob> Job = MakeShared<FRunMeshOpsJob>();
	Job->OnComplete = OnComplete;

	FString OutputName;
	const TArray<TSharedPtr<FJsonValue>>* OpValues = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("ops"), OpValues) || OpValues->IsEmpty())
	{
		OnComplete(MakeErrorResult(TEXT("A non-empty ops list is required.")));
		return;
	}
	// No input path: the ops start from an empty mesh (Start checks the first op can).
	Params->TryGetStringField(TEXT("inputPath"), Job->InputPath);
	Params->TryGetStringField(TEXT("inputHash"), Job->InputHash);
	if (Job->InputPath.IsEmpty() != Job->InputHash.IsEmpty())
	{
		OnComplete(MakeErrorResult(TEXT("Pass inputPath and inputHash together, or neither.")));
		return;
	}
	if (OpValues->Num() > MaxOpsPerCall)
	{
		OnComplete(MakeErrorResult(FString::Printf(TEXT("At most %d ops per call."), MaxOpsPerCall)));
		return;
	}
	Params->TryGetStringField(TEXT("outputName"), OutputName);
	Params->TryGetStringField(TEXT("scopeId"), Job->ScopeId);
	Params->TryGetBoolField(TEXT("preview"), Job->bPreview);

	for (const TSharedPtr<FJsonValue>& Value : *OpValues)
	{
		const TSharedPtr<FJsonObject>* OpObject = nullptr;
		FOpRequest Request;
		if (!Value.IsValid() || !Value->TryGetObject(OpObject) || !(*OpObject)->TryGetStringField(TEXT("op"), Request.Id))
		{
			OnComplete(MakeErrorResult(TEXT("Each ops entry needs an 'op' id.")));
			return;
		}
		const TSharedPtr<FJsonObject>* Args = nullptr;
		if ((*OpObject)->TryGetObjectField(TEXT("args"), Args))
		{
			Request.Args = *Args;
		}
		const TSharedPtr<FJsonObject>* Inputs = nullptr;
		if ((*OpObject)->TryGetObjectField(TEXT("inputs"), Inputs))
		{
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Inputs)->Values)
			{
				const TSharedPtr<FJsonObject>* FileObject = nullptr;
				FInputFile File;
				const bool bObject = Pair.Value.IsValid() && Pair.Value->TryGetObject(FileObject);
				const bool bSelection = bObject && (*FileObject)->TryGetStringField(TEXT("selection"), File.Selection) && !File.Selection.IsEmpty();
				const bool bData = bObject && (*FileObject)->TryGetStringField(TEXT("data"), File.Data) && !File.Data.IsEmpty();
				const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
				if (bObject && (*FileObject)->TryGetArrayField(TEXT("items"), Items))
				{
					File.Items = *Items;
					File.bItems = true;
				}
				if (bObject)
				{
					(*FileObject)->TryGetStringField(TEXT("indexType"), File.IndexType);
					bool bClosed = false;
					if ((*FileObject)->TryGetBoolField(TEXT("closed"), bClosed))
					{
						File.bClosed = bClosed;
					}
				}
				if (!bObject || (!bSelection && !bData && !File.bItems
					&& (!(*FileObject)->TryGetStringField(TEXT("path"), File.Path) || File.Path.IsEmpty()
						|| !(*FileObject)->TryGetStringField(TEXT("hash"), File.Hash) || File.Hash.IsEmpty())))
				{
					OnComplete(MakeErrorResult(FString::Printf(TEXT("Input '%s' of %s needs a path and a hash, a selection, a list (data) or items."), *FString(Pair.Key), *Request.Id)));
					return;
				}
				Request.Inputs.Emplace(FString(Pair.Key), MoveTemp(File));
			}
		}
		Job->Requests.Add(MoveTemp(Request));
	}

	if (OutputName.IsEmpty())
	{
		FString LastFunction;
		Job->Requests.Last().Id.Split(TEXT("."), nullptr, &LastFunction);
		OutputName = (Job->InputPath.IsEmpty() ? FString(TEXT("Mesh")) : FPaths::GetBaseFilename(Job->InputPath)) + TEXT("_") + LastFunction;
	}
	Job->OutBase = MakeOutputBase(OutputName);

	// Start from the editor timer: the job may finish on this same frame (cache
	// hit, tiny mesh) and the glTF export must not run inside a ticker.
	UE::UnrealCanvasBridge::RunOnEditorTimer([Job]() { Job->Start(); },
		[OnComplete]() { OnComplete(MakeErrorResult(TEXT("Mesh ops need a running editor."))); });
}

namespace UE::UnrealCanvasBridge
{
	void AddMeshOpsTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.PanelTools.Append({
			MakeShared<FUnrealCanvasListMeshOpsTool>(),
			MakeShared<FUnrealCanvasRunMeshOpsTool>(),
			MakeShared<FUnrealCanvasBakeMeshTexturesTool>(),
		});
	}
}
