// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshOps/UnrealCanvasMeshIO.h"

#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "ConversionUtils/SceneComponentToDynamicMesh.h"
#include "DynamicMesh/DynamicBoneAttribute.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicVertexSkinWeightsAttribute.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicMesh/Operations/MergeCoincidentMeshEdges.h"
#include "DynamicMeshEditor.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StaticMesh.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshAssetFunctions.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInterface.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasGltfExport.h"
#include "MeshDescription.h"
#include "MeshOps/UnrealCanvasMeshSidecar.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "SkinnedAssetCompiler.h"
#include "StaticMeshAttributes.h"
#include "UDynamicMesh.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include <atomic>

namespace UE::UnrealCanvasBridge::MeshOps
{
namespace
{
	constexpr double ConversionTimeoutSeconds = 600.0;
	constexpr double OutputMaxAgeSeconds = 24.0 * 3600.0;
	constexpr int32 MaxOutputNameLength = 128;

	FString OutputRoot()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasMeshOps")));
	}

	std::atomic<int32> GMeshWork{0};
	FDelegateHandle GExitWaitHandle;
	// Engine pre-exit has stopped and waited for mesh work. Game thread only.
	bool GWaitedAtPreExit = false;
	TFunction<void()> GStopMeshWork;

	/** What a mesh carries of a rig: nothing, bones alone, or bones and bone weights. */
	enum class ERig : uint8 { None, BonesOnly, Skinned };

	/**
	 * Whether the glTF exporter reads LOD's skin weights right. It sizes the
	 * bone indices in the weight buffer from each material's largest skeleton
	 * bone index, while the build stores 16-bit indices only when a section's
	 * own bone map passes 256 entries. When the two disagree (a rig of more than
	 * 256 bones) it reads the wrong weights, and past the buffer.
	 */
	bool GltfReadsSkinWeights(const FSkeletalMeshLODRenderData& LOD)
	{
		const bool b16BitIndices = LOD.SkinWeightVertexBuffer.Use16BitBoneIndex();
		TMap<int32, int32> MaxBoneByMaterial;
		for (const FSkelMeshRenderSection& Section : LOD.RenderSections)
		{
			int32& Max = MaxBoneByMaterial.FindOrAdd(Section.MaterialIndex, -1);
			for (const FBoneIndexType Bone : Section.BoneMap)
			{
				Max = FMath::Max(Max, int32(Bone));
			}
		}
		for (const TPair<int32, int32>& Material : MaxBoneByMaterial)
		{
			if ((Material.Value > MAX_uint8) != b16BitIndices)
			{
				return false;
			}
		}
		return true;
	}

	/** The skin weight profile a skeletal build writes and a .glb carries (FSkeletalMeshAttributes::DefaultSkinWeightProfileName;
	 *  a None profile name means it too). */
	bool IsDefaultSkinProfile(FName Profile)
	{
		return Profile.IsNone() || Profile.IsEqual(FName(TEXT("Default")), ENameCase::IgnoreCase);
	}

	/**
	 * Mesh's rig. A mesh with bones and bone weights in its default profile
	 * (the one a skeletal build writes) is built as a skeletal mesh, so its rig
	 * is checked: its bones must form a skeleton (CheckSkeletonBones), and the
	 * build would drop a weight for a bone past the last. Those are refused
	 * with OutError. Bones without such weights are not built, so not checked.
	 * OutNote says what of the rig the .glb leaves out. Any thread, while
	 * nothing else edits Mesh.
	 */
	ERig ReadRig(const UDynamicMesh* Mesh, FString& OutError, FString& OutNote)
	{
		ERig Rig = ERig::None;
		Mesh->ProcessMesh([&Rig, &OutError, &OutNote](const UE::Geometry::FDynamicMesh3& M)
		{
			const UE::Geometry::FDynamicMeshAttributeSet* Attributes = M.HasAttributes() ? M.Attributes() : nullptr;
			if (!Attributes || !Attributes->HasBones() || Attributes->GetNumBones() == 0)
			{
				return;
			}
			UE::AnimationCore::FBoneWeights Weights;
			auto HasWeights = [&M, &Weights](const UE::Geometry::FDynamicMeshVertexSkinWeightsAttribute* Profile)
			{
				for (const int32 Vid : M.VertexIndicesItr())
				{
					Profile->GetValue(Vid, Weights);
					if (Weights.Num() > 0)
					{
						return true;
					}
				}
				return false;
			};
			// The Default profile, and the other profiles that hold weights, which a .glb leaves out.
			const UE::Geometry::FDynamicMeshVertexSkinWeightsAttribute* Default = nullptr;
			TArray<FString> Others;
			for (const TPair<FName, TUniquePtr<UE::Geometry::FDynamicMeshVertexSkinWeightsAttribute>>& Profile : Attributes->GetSkinWeightsAttributes())
			{
				if (IsDefaultSkinProfile(Profile.Key))
				{
					Default = Profile.Value.Get();
				}
				else if (HasWeights(Profile.Value.Get()))
				{
					Others.Add(Profile.Key.ToString());
				}
			}
			const bool bWeighted = Default && HasWeights(Default);
			const FString OtherProfiles = FString::Join(Others, TEXT(", "));
			if (!bWeighted)
			{
				Rig = ERig::BonesOnly;
				OutNote = Others.IsEmpty()
					? FString(TEXT("The mesh has bones but no bone weights, so the .glb has no skeleton. The next mesh op still gets the bones."))
					: FString::Printf(TEXT("The mesh's bone weights are in the %s profile, and a .glb carries only the Default profile, so it has no skeleton. The next mesh op still gets the bones and weights."), *OtherProfiles);
				return;
			}
			FString BonesError;
			if (!CheckSkeletonBones(*Attributes, BonesError))
			{
				OutError = BonesError + TEXT(" The mesh cannot be written as a skeletal mesh.");
				return;
			}
			const int32 NumBones = Attributes->GetNumBones();
			for (const int32 Vid : M.VertexIndicesItr())
			{
				Default->GetValue(Vid, Weights);
				for (const UE::AnimationCore::FBoneWeight& Weight : Weights)
				{
					if (Weight.GetBoneIndex() >= NumBones)
					{
						OutError = FString::Printf(TEXT("Vertex %d has a weight for bone %d, and the mesh has %d bones."), Vid, int32(Weight.GetBoneIndex()), NumBones);
						return;
					}
				}
			}
			if (!Others.IsEmpty())
			{
				OutNote = FString::Printf(TEXT("The .glb carries the Default bone weights only, not the %s profile."), *OtherProfiles);
			}
			Rig = ERig::Skinned;
		});
		return OutError.IsEmpty() ? Rig : ERig::None;
	}
}

void BeginMeshWork()
{
	++GMeshWork;
}

void EndMeshWork()
{
	--GMeshWork;
}

void WaitForMeshWork()
{
	// No time limit: tearing UObjects down under a running op would crash. A
	// heavy op can take minutes, so the wait says so every 10 s.
	double NextLog = 0.0;
	while (GMeshWork.load() > 0)
	{
		if (FPlatformTime::Seconds() >= NextLog)
		{
			UE_LOGF(LogUnrealCanvasBridge, Display, "Waiting for %d mesh tool task(s) to finish.", GMeshWork.load());
			NextLog = FPlatformTime::Seconds() + 10.0;
		}
		FPlatformProcess::Sleep(0.05f);
	}
}

void RegisterMeshWorkExitWait(TFunction<void()> StopNewWork)
{
	GWaitedAtPreExit = false;
	GStopMeshWork = MoveTemp(StopNewWork);
	GExitWaitHandle = FCoreDelegates::OnEnginePreExit.AddLambda([]()
	{
		// Stop here, with every module still loaded: the GeometryScript plugins
		// load after this module, so they unload before its ShutdownModule.
		GStopMeshWork();
		WaitForMeshWork();
		GWaitedAtPreExit = true;
	});
}

void UnregisterMeshWorkExitWait()
{
	FCoreDelegates::OnEnginePreExit.Remove(GExitWaitHandle);
	GExitWaitHandle.Reset();
	if (!GWaitedAtPreExit)
	{
		// Shut down before exit: the module does not support unloading, so it is
		// abandoned with its code loaded. Nothing has waited yet and the pool is
		// still running, so stop and wait for all of it, as pre-exit does.
		GStopMeshWork();
		GStopMeshWork.Reset();
		WaitForMeshWork();
		return;
	}
	GStopMeshWork.Reset();
	// Engine pre-exit already waited for running work. What is left here can be
	// a pool task that will never run (the pool stops taking work at exit), so
	// this wait is bounded.
	const double GiveUpAt = FPlatformTime::Seconds() + 30.0;
	while (GMeshWork.load() > 0 && FPlatformTime::Seconds() < GiveUpAt)
	{
		FPlatformProcess::Sleep(0.05f);
	}
	if (GMeshWork.load() > 0)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "Unloading with %d mesh tool task(s) still queued.", GMeshWork.load());
	}
}

double MsSince(double Seconds)
{
	return (FPlatformTime::Seconds() - Seconds) * 1000.0;
}

FString ForwardSlashes(FString Path)
{
	Path.ReplaceInline(TEXT("\\"), TEXT("/"));
	return Path;
}

void PruneOldOutputs()
{
	const FString Root = OutputRoot();
	TArray<FString> Dirs;
	IFileManager::Get().FindFiles(Dirs, *(Root / TEXT("*")), /*Files*/ false, /*Dirs*/ true);
	const FDateTime Now = FDateTime::UtcNow();
	for (const FString& Dir : Dirs)
	{
		if (Dir == TEXT("Sidecars"))
		{
			continue; // pruned by its own rule, PruneSidecarStore
		}
		const FString Path = Root / Dir;
		const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*Path);
		if (Stamp != FDateTime::MinValue() && (Now - Stamp).GetTotalSeconds() > OutputMaxAgeSeconds)
		{
			IFileManager::Get().DeleteDirectory(*Path, /*RequireExists*/ false, /*Tree*/ true);
		}
	}
}

FString MakeOutputBase(const FString& Name)
{
	const FString Dir = FPaths::Combine(OutputRoot(), FGuid::NewGuid().ToString(EGuidFormats::Digits));
	IFileManager::Get().MakeDirectory(*Dir, /*Tree*/ true);
	// The name becomes an FName and a file name: keep it well inside both limits.
	return FPaths::Combine(Dir, ObjectTools::SanitizeObjectName(Name).Left(MaxOutputNameLength));
}

FString DebugText(const UGeometryScriptDebug* Debug, int32 From)
{
	TArray<FString> Lines;
	if (Debug)
	{
		for (int32 I = From; I < Debug->Messages.Num(); ++I)
		{
			Lines.Add(Debug->Messages[I].Message.ToString());
		}
	}
	return FString::Join(Lines, TEXT(" "));
}

FJsonDomBuilder::FObject JsonStringProperty(const TCHAR* Description)
{
	FJsonDomBuilder::FObject Prop;
	Prop.Set(TEXT("type"), TEXT("string"));
	Prop.Set(TEXT("description"), Description);
	return Prop;
}

bool CheckSkeletonBones(const UE::Geometry::FDynamicMeshAttributeSet& Attributes, FString& OutError)
{
	const int32 NumBones = Attributes.GetNumBones();
	if (NumBones > MAX_uint16)
	{
		OutError = FString::Printf(TEXT("The mesh has %d bones; a skeleton can have at most %d."), NumBones, int32(MAX_uint16));
		return false;
	}
	const UE::Geometry::FDynamicMeshBoneNameAttribute* Names = Attributes.GetBoneNames();
	const UE::Geometry::FDynamicMeshBoneParentIndexAttribute* Parents = Attributes.GetBoneParentIndices();
	const UE::Geometry::FDynamicMeshBonePoseAttribute* Poses = Attributes.GetBonePoses();
	if (!Names || !Parents || !Poses || Names->Num() != NumBones || Parents->Num() != NumBones || Poses->Num() != NumBones)
	{
		OutError = TEXT("The mesh's bones are incomplete (names, parents or poses missing).");
		return false;
	}
	TSet<FName> Seen;
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		const FName Name = Names->GetValue(Bone);
		bool bDuplicate = false;
		Seen.Add(Name, &bDuplicate);
		if (Name.IsNone() || bDuplicate)
		{
			OutError = FString::Printf(TEXT("Bone %d of the mesh is named '%s', which is empty or another bone's name (bone names ignore case)."), Bone, *Name.ToString());
			return false;
		}
		const int32 Parent = Parents->GetValue(Bone);
		if (Bone == 0 ? Parent != INDEX_NONE : (Parent < 0 || Parent >= Bone))
		{
			OutError = FString::Printf(TEXT("Bone %d of the mesh ('%s') has parent %d; a skeleton needs one root, bone 0, and each parent before its bone."),
				Bone, *Name.ToString(), Parent);
			return false;
		}
	}
	return true;
}

USkeleton* MakeSkeletonFromBones(const UDynamicMesh* Mesh, FString& OutError)
{
	check(IsInGameThread());
	TArray<FMeshBoneInfo> Infos;
	TArray<FTransform> Poses;
	Mesh->ProcessMesh([&Infos, &Poses, &OutError](const UE::Geometry::FDynamicMesh3& M)
	{
		const UE::Geometry::FDynamicMeshAttributeSet* Attributes = M.HasAttributes() ? M.Attributes() : nullptr;
		if (!Attributes || !Attributes->HasBones() || Attributes->GetNumBones() == 0)
		{
			OutError = TEXT("The mesh has no bones: pass a rigged mesh, whose bones make the skeleton.");
			return;
		}
		if (!CheckSkeletonBones(*Attributes, OutError))
		{
			return;
		}
		for (int32 Bone = 0; Bone < Attributes->GetNumBones(); ++Bone)
		{
			const FName Name = Attributes->GetBoneNames()->GetValue(Bone);
			Infos.Emplace(Name, Name.ToString(), Attributes->GetBoneParentIndices()->GetValue(Bone));
			Poses.Add(Attributes->GetBonePoses()->GetValue(Bone));
		}
	});
	if (!OutError.IsEmpty())
	{
		return nullptr;
	}
	USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient);
	{
		// Rebuilds the skeleton's reference skeleton when it goes out of scope.
		FReferenceSkeletonModifier Modifier(Skeleton);
		for (int32 Bone = 0; Bone < Infos.Num(); ++Bone)
		{
			Modifier.Add(Infos[Bone], Poses[Bone]);
		}
	}
	return Skeleton;
}

FJsonDomBuilder::FArray JsonStringArray(const TArray<FString>& Strings)
{
	FJsonDomBuilder::FArray Out;
	for (const FString& S : Strings)
	{
		Out.Add(S);
	}
	return Out;
}

// ---------------------------------------------------------------------------
// FMeshLoad
// ---------------------------------------------------------------------------

FMeshLoad::FMeshLoad(FString InPath, FString InHash)
	: Path(MoveTemp(InPath))
	, Hash(InHash.ToLower())
{
}

FMeshLoad::~FMeshLoad() = default;

void FMeshLoad::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Imported);
	Collector.AddReferencedObject(Mesh);
	Collector.AddReferencedObject(Debug);
	Collector.AddReferencedObjects(Materials);
}

void FMeshLoad::Start(FOnLoaded OnLoaded)
{
	check(IsInGameThread());
	Callback = MoveTemp(OnLoaded);

	if (Path.IsEmpty())
	{
		Mesh = NewObject<UDynamicMesh>(GetTransientPackage(), NAME_None, RF_Transient);
		Source = TEXT("none");
		Finish(FString());
		return;
	}

	UUnrealCanvasAssetConversionCache* Cache = GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr;
	if (!Cache)
	{
		Finish(TEXT("Conversion cache subsystem unavailable."));
		return;
	}
	FSoftObjectPath Primary;
	switch (Cache->ResolveOrEnqueue(TEXT("mesh"), Path, Hash, Primary))
	{
	case UUnrealCanvasAssetConversionCache::EResolve::Hit:
		OnImported(Primary);
		return;
	case UUnrealCanvasAssetConversionCache::EResolve::Pending:
		break;
	default:
		Finish(FString::Printf(TEXT("Could not import %s. Mesh tools need a .glb inside Unreal Canvas storage and its SHA-256."), *FPaths::GetCleanFilename(Path)));
		return;
	}

	const FString Key = UUnrealCanvasAssetConversionCache::MakeKey(Hash, UUnrealCanvasAssetConversionCache::RecipeForKind(TEXT("mesh")));
	ConversionHandle = Cache->OnEntryReady.AddLambda(
		[Self = AsShared(), Key](const FString& ReadyKey, bool bSuccess, const FSoftObjectPath& Ready)
	{
		if (ReadyKey != Key)
		{
			return;
		}
		// A local reference: StopWaiting removes this lambda, and with it Self.
		TSharedRef<FMeshLoad> Load = Self;
		Load->StopWaiting();
		if (bSuccess)
		{
			Load->OnImported(Ready);
		}
		else
		{
			Load->Finish(FString::Printf(TEXT("Importing %s failed."), *FPaths::GetCleanFilename(Load->Path)));
		}
	});
	TimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[Weak = AsWeak()](float) -> bool
	{
		if (TSharedPtr<FMeshLoad> Load = Weak.Pin())
		{
			Load->TimeoutHandle.Reset();
			Load->Finish(TEXT("Timed out waiting for the mesh to import."));
		}
		return false;
	}), ConversionTimeoutSeconds);
}

void FMeshLoad::Cancel()
{
	check(IsInGameThread());
	bDone = true;
	StopWaiting();
	Callback = nullptr;
}

void FMeshLoad::StopWaiting()
{
	if (ConversionHandle.IsValid())
	{
		if (UUnrealCanvasAssetConversionCache* Cache = GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr)
		{
			Cache->OnEntryReady.Remove(ConversionHandle);
		}
		ConversionHandle.Reset();
	}
	if (TimeoutHandle.IsValid())
	{
		FTSTicker::RemoveTicker(TimeoutHandle);
		TimeoutHandle.Reset();
	}
}

void FMeshLoad::OnImported(const FSoftObjectPath& Primary)
{
	check(IsInGameThread());
	if (bDone)
	{
		return;
	}
	UObject* Loaded = Primary.TryLoad();
	UStaticMesh* Static = Cast<UStaticMesh>(Loaded);
	USkeletalMesh* Skeletal = Cast<USkeletalMesh>(Loaded);
	if (!Static && !Skeletal)
	{
		Finish(FString::Printf(TEXT("The imported mesh did not load (%s)."), *Primary.ToString()));
		return;
	}
	Imported = Loaded;
	// The sidecar is found by the bytes at Path, the import by the caller's
	// hash. Count the import's triangles, per slot, for ReadSidecar to check that
	// both are the same mesh and that its material IDs land on the right slots.
	if (Static)
	{
		for (const FStaticMaterial& Slot : Static->GetStaticMaterials())
		{
			Materials.Add(Slot.MaterialInterface);
			SlotNames.Add(Slot.MaterialSlotName);
		}
		// One slot needs only the count the import cached; with several, the mesh
		// description is read, mapping polygon groups to slots the way
		// CopyFromImport's copy does.
		const bool bHiRes = Static->IsHiResMeshDescriptionValid();
		const uint32 CachedTriangles = (bHiRes ? Static->GetHiResSourceModel() : Static->GetSourceModel(0)).CacheMeshDescriptionTrianglesCount;
		const FMeshDescription* Description = Materials.Num() < 2 ? nullptr
			: bHiRes ? Static->GetHiResMeshDescription() : Static->GetMeshDescription(0);
		if (Materials.Num() == 1 && CachedTriangles != MAX_uint32)
		{
			SlotTriangles = { int32(CachedTriangles) };
		}
		else if (Description)
		{
			const TArray<int32> StaticGroupToSlot = UE::Conversion::GetPolygonGroupToMaterialIndexMap(Static, UE::Conversion::EMeshLODType::MaxAvailable, 0);
			SlotTriangles.Init(0, Materials.Num());
			int32 Group = 0;
			for (const FPolygonGroupID GroupID : Description->PolygonGroups().GetElementIDs())
			{
				const int32 Slot = StaticGroupToSlot.IsValidIndex(Group) ? StaticGroupToSlot[Group] : Group;
				if (SlotTriangles.IsValidIndex(Slot))
				{
					SlotTriangles[Slot] += Description->GetNumPolygonGroupTriangles(GroupID);
				}
				++Group;
			}
		}
	}
	else
	{
		// A skinned GLB: its bones and bone weights come with the copy.
		const TArray<FSkeletalMaterial>& SkeletalMaterials = Skeletal->GetMaterials();
		for (const FSkeletalMaterial& Slot : SkeletalMaterials)
		{
			Materials.Add(Slot.MaterialInterface);
			SlotNames.Add(Slot.MaterialSlotName);
		}
		// The copy's material IDs are its polygon group IDs. Each group goes to the
		// slot with its imported name.
		if (const FMeshDescription* Description = Skeletal->HasMeshDescription(0) ? Skeletal->GetMeshDescription(0) : nullptr)
		{
			const TPolygonGroupAttributesConstRef<FName> GroupSlotNames = FStaticMeshConstAttributes(*Description).GetPolygonGroupMaterialSlotNames();
			SlotTriangles.Init(0, Materials.Num());
			bool bIdentity = true;
			int32 Position = 0;
			for (const FPolygonGroupID GroupID : Description->PolygonGroups().GetElementIDs())
			{
				const int32 Group = GroupID.GetValue();
				const FName GroupName = GroupSlotNames.IsValid() ? GroupSlotNames[GroupID] : NAME_None;
				// An unnamed group names no slot (it would match an unnamed slot).
				const int32 Named = GroupName.IsNone() ? INDEX_NONE
					: SkeletalMaterials.IndexOfByPredicate([GroupName](const FSkeletalMaterial& Slot) { return Slot.ImportedMaterialSlotName == GroupName; });
				// A group no slot is named for takes the slot at its position, as the skeletal build does.
				const int32 Slot = Named != INDEX_NONE ? Named : Position;
				++Position;
				if (GroupToSlot.Num() <= Group)
				{
					const int32 From = GroupToSlot.Num();
					GroupToSlot.SetNum(Group + 1);
					for (int32 I = From; I <= Group; ++I)
					{
						GroupToSlot[I] = I;
					}
				}
				GroupToSlot[Group] = Slot;
				bIdentity &= Slot == Group;
				if (SlotTriangles.IsValidIndex(Slot))
				{
					SlotTriangles[Slot] += Description->GetNumPolygonGroupTriangles(GroupID);
				}
			}
			if (bIdentity)
			{
				GroupToSlot.Reset();
			}
		}
	}
	Mesh = NewObject<UDynamicMesh>(GetTransientPackage(), NAME_None, RF_Transient);
	Debug = NewObject<UGeometryScriptDebug>(GetTransientPackage(), NAME_None, RF_Transient);
	BeginMeshWork();
	Async(EAsyncExecution::ThreadPool, [Self = AsShared().ToSharedPtr()]() mutable
	{
		const bool bFromSidecar = Self->ReadSidecar();
		// Hand this reference to the game thread, so the load is never released
		// (and destroyed) on a worker.
		AsyncTask(ENamedThreads::GameThread, [Self = MoveTemp(Self), bFromSidecar]()
		{
			if (bFromSidecar)
			{
				Self->Finish(FString());
			}
			else
			{
				Self->CopyFromImport();
			}
		});
		EndMeshWork();
	});
}

bool FMeshLoad::ReadSidecar()
{
	const FString SidecarPath = SidecarPathForHash(HashFile(Path));
	if (!IFileManager::Get().FileExists(*SidecarPath))
	{
		return false;
	}
	UE::Geometry::FDynamicMesh3 Read;
	int32 SidecarMaterials = 0;
	FString Error;
	if (ReadMeshSidecar(SidecarPath, Read, SidecarMaterials, Error))
	{
		// Material IDs in the sidecar index the slots of the mesh it was
		// written from; the GLB's import must have the same slots, in order.
		if (SidecarMaterials != Materials.Num())
		{
			Error = FString::Printf(TEXT("it has %d material slots, the mesh has %d"), SidecarMaterials, Materials.Num());
		}
		else if (!SlotsMatch(Read))
		{
			Error = TEXT("its triangles per material do not match the GLB's");
		}
		else
		{
			Mesh->SetMesh(MoveTemp(Read));
			Source = TEXT("sidecar");
			return true;
		}
	}
	Warnings.Add(TEXT("Sidecar ignored, used the GLB: ") + Error);
	return false;
}

bool FMeshLoad::SlotsMatch(const UE::Geometry::FDynamicMesh3& M) const
{
	if (SlotTriangles.IsEmpty())
	{
		return true;
	}
	const UE::Geometry::FDynamicMeshMaterialAttribute* Ids = M.HasAttributes() ? M.Attributes()->GetMaterialID() : nullptr;
	TArray<int32> Counts;
	Counts.Init(0, SlotTriangles.Num());
	for (const int32 Tid : M.TriangleIndicesItr())
	{
		const int32 Id = Ids ? Ids->GetValue(Tid) : 0;
		if (!Counts.IsValidIndex(Id))
		{
			return false;
		}
		++Counts[Id];
	}
	return Counts == SlotTriangles;
}

void FMeshLoad::CopyFromImport()
{
	check(IsInGameThread());
	if (bDone)
	{
		return;
	}
	FGeometryScriptCopyMeshFromAssetOptions AssetOptions;
	FGeometryScriptMeshReadLOD ReadLOD;
	EGeometryScriptOutcomePins Outcome = EGeometryScriptOutcomePins::Failure;
	if (USkeletalMesh* Skeletal = Cast<USkeletalMesh>(Imported))
	{
		UGeometryScriptLibrary_StaticMeshFunctions::CopyMeshFromSkeletalMesh(Skeletal, Mesh, AssetOptions, ReadLOD, Outcome, Debug);
		if (Outcome == EGeometryScriptOutcomePins::Success && !GroupToSlot.IsEmpty())
		{
			Mesh->EditMesh([this](UE::Geometry::FDynamicMesh3& M)
			{
				UE::Geometry::FDynamicMeshMaterialAttribute* Ids = M.HasAttributes() ? M.Attributes()->GetMaterialID() : nullptr;
				for (const int32 Tid : M.TriangleIndicesItr())
				{
					const int32 Group = Ids ? Ids->GetValue(Tid) : 0;
					if (Ids && GroupToSlot.IsValidIndex(Group))
					{
						Ids->SetValue(Tid, GroupToSlot[Group]);
					}
				}
			});
		}
	}
	else
	{
		UGeometryScriptLibrary_StaticMeshFunctions::CopyMeshFromStaticMeshV2(
			CastChecked<UStaticMesh>(Imported), Mesh, AssetOptions, ReadLOD, Outcome, /*bUseSectionMaterials*/ false, Debug);
	}
	if (Outcome != EGeometryScriptOutcomePins::Success)
	{
		Finish(TEXT("Could not read the imported mesh. ") + DebugText(Debug));
		return;
	}
	Source = TEXT("glb");

	// glTF has one index per vertex for all attributes, so the import splits every
	// vertex a UV seam or hard edge runs through, and ops that need connectivity
	// crack or crease along those open edges. Merge them back, on a worker, and weld
	// the attributes that agree across them; values that differ, like a seam's UVs, stay split.
	BeginMeshWork();
	Async(EAsyncExecution::ThreadPool, [Self = AsShared().ToSharedPtr()]() mutable
	{
		Self->Mesh->EditMesh([&Self](UE::Geometry::FDynamicMesh3& M)
		{
			UE::Geometry::FDynamicMeshEditor Editor(&M);
			UE::Geometry::FDynamicMeshEditResult SplitResult;
			Editor.SplitBowties(SplitResult);
			UE::Geometry::FMergeCoincidentMeshEdges Merge(&M);
			Merge.bWeldAttrsOnMergedEdges = true;

			// Unit vectors weld when Abs(1 - Dot) is at most the threshold, and the default
			// of 0 keeps equal normals apart whenever their dot product rounds off 1. Allow
			// 0.1 degrees, as the Weld Edges tool does. UVs and colors weld only when equal.
			const float UnitVectorThreshold = FMath::Abs(1.f - FMath::Cos(FMath::DegreesToRadians(0.1f)));
			Merge.SplitAttributeWelder.NormalVecDotThreshold = UnitVectorThreshold;
			Merge.SplitAttributeWelder.TangentVecDotThreshold = UnitVectorThreshold;
			Merge.Apply();

			// Welding attributes can join overlay elements into bowties.
			if (M.HasAttributes())
			{
				M.Attributes()->SplitAllBowties();
			}
			M.CompactInPlace();
			UE_LOGF(LogUnrealCanvasBridge, Verbose, "Mesh tools: %ls had %d open edges, %d after welding.",
				*FPaths::GetCleanFilename(Self->Path), Merge.InitialNumBoundaryEdges, Merge.FinalNumBoundaryEdges);
		});
		// As in OnImported: the load is released on the game thread, never on a worker.
		AsyncTask(ENamedThreads::GameThread, [Self = MoveTemp(Self)]()
		{
			Self->Finish(FString());
		});
		EndMeshWork();
	});
}

void FMeshLoad::Finish(const FString& Error)
{
	check(IsInGameThread());
	if (bDone)
	{
		return;
	}
	bDone = true;
	StopWaiting();
	// A bone attribute with no bones carries nothing, and GeometryScript's bone
	// functions check that one is not empty (CopyBonesFromMesh's source mesh).
	if (Error.IsEmpty() && Mesh)
	{
		Mesh->EditMesh([](UE::Geometry::FDynamicMesh3& M)
		{
			if (M.HasAttributes() && M.Attributes()->HasBones() && M.Attributes()->GetNumBones() == 0)
			{
				M.Attributes()->DisableBones();
			}
		});
	}
	// Deliver from the editor timer: callers go on to export, which must not run
	// inside a ticker. The callback is moved out first because a caller may
	// Cancel() this load from inside it.
	RunOnEditorTimer([Self = AsShared(), Error]()
	{
		if (FOnLoaded Deliver = MoveTemp(Self->Callback))
		{
			Deliver(Error);
		}
	},
	[Self = AsShared()]()
	{
		if (FOnLoaded Deliver = MoveTemp(Self->Callback))
		{
			Deliver(TEXT("No editor."));
		}
	});
}

// ---------------------------------------------------------------------------
// Output
// ---------------------------------------------------------------------------

void EnsureNormals(UDynamicMesh* Mesh)
{
	Mesh->EditMesh([](UE::Geometry::FDynamicMesh3& M)
	{
		M.EnableAttributes();
		UE::Geometry::FDynamicMeshNormalOverlay* Normals = M.Attributes()->PrimaryNormals();
		if (Normals && Normals->ElementCount() == 0)
		{
			UE::Geometry::FMeshNormals::InitializeOverlayToPerVertexNormals(Normals, /*bUseMeshVertexNormalsIfAvailable*/ false);
		}
	});
}

void WriteMeshOutput(UDynamicMesh* Mesh, const TArray<TObjectPtr<UMaterialInterface>>& Materials, const TArray<FName>& SlotNames,
	const FString& BasePath, UGeometryScriptDebug* Debug, TFunction<void(const FString& Error, const FMeshOutput& Output)> OnDone,
	bool bKeepTangents)
{
	check(IsInGameThread());
	FMeshOutput Out;
	Out.GlbPath = BasePath + TEXT(".glb");

	const double BuildStart = FPlatformTime::Seconds();

	// A mesh with no UV channel crashes the render thread when its vertex
	// factory is made (a null texture coordinate buffer). A mesh left without
	// one (UV channel count set to 0, a UV layout mesh) gets one empty channel.
	Mesh->EditMesh([](UE::Geometry::FDynamicMesh3& M)
	{
		M.EnableAttributes();
		if (M.Attributes()->NumUVLayers() == 0)
		{
			M.Attributes()->SetNumUVLayers(1);
		}
	});

	FString RigError;
	FString RigNote;
	const ERig Rig = ReadRig(Mesh, RigError, RigNote);
	if (!RigError.IsEmpty())
	{
		OnDone(RigError, Out);
		return;
	}
	if (!RigNote.IsEmpty())
	{
		Out.Warnings.Add(RigNote);
	}

	// GeometryScript marks the mesh it writes transactional and calls Modify():
	// an open editor transaction would keep this transient mesh in the undo buffer.
	TGuardValue<ITransaction*> NoUndo(GUndo, nullptr);
	FGeometryScriptMeshWriteLOD WriteLOD;
	EGeometryScriptOutcomePins Outcome = EGeometryScriptOutcomePins::Failure;
	const int32 MessagesBefore = Debug ? Debug->Messages.Num() : 0;
	TStrongObjectPtr<UObject> Output;
	bool bStatic = Rig != ERig::Skinned;
	if (!bStatic)
	{
		// GeometryScript writes no skeletal mesh under /Engine, the transient
		// package's root, so this one has a transient package of its own.
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/UnrealCanvasMeshOps/%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		if (!Package)
		{
			OnDone(TEXT("Could not make a package for the output skeletal mesh."), Out);
			return;
		}
		Package->SetFlags(RF_Transient);
		USkeletalMesh* Skeletal = NewObject<USkeletalMesh>(Package, FName(*ObjectTools::SanitizeObjectName(FPaths::GetBaseFilename(Out.GlbPath))), RF_Transient);
		Output.Reset(Skeletal);
		// Its skeleton is the mesh's bones. The build runs below, once the LOD's
		// settings are set, as for a static mesh.
		FGeometryScriptCopyMeshToAssetOptions Options;
		Options.bEmitTransaction = false;
		Options.bDeferMeshPostEditChange = true;
		Options.BoneHierarchyMismatchHandling = EGeometryScriptBoneHierarchyMismatchHandling::CreateNewReferenceSkeleton;
		Options.bEnableRecomputeNormals = false;
		Options.bEnableRecomputeTangents = !bKeepTangents;
		Options.bEnableRemoveDegenerates = false;
		Options.bReplaceMaterials = true;
		Options.NewMaterials = Materials;
		Options.NewMaterialSlotNames = SlotNames;
		UGeometryScriptLibrary_StaticMeshFunctions::CopyMeshToSkeletalMesh(Mesh, Skeletal, Options, WriteLOD, Outcome, Debug);
		FSkeletalMeshLODInfo* LOD = Outcome == EGeometryScriptOutcomePins::Success ? Skeletal->GetLODInfo(0) : nullptr;
		if (LOD)
		{
			// The export reads the render data: full precision UVs and tangents.
			// Weights stay at 8 bits (1/255): the glTF exporter reads the weight
			// buffer as 8-bit, and a 16-bit one makes it index past a bone map (a
			// fatal check, FGLTFBoneIndexBufferConverter).
			LOD->BuildSettings.bUseFullPrecisionUVs = true;
			LOD->BuildSettings.bUseHighPrecisionTangentBasis = true;
			Skeletal->PostEditChange();
			// The build can compile on a worker.
			USkinnedAsset* const Compiling = Skeletal;
			FSkinnedAssetCompilingManager::Get().FinishCompilation(MakeArrayView(&Compiling, 1));
			const FSkeletalMeshRenderData* RenderData = Skeletal->GetResourceForRendering();
			if (!RenderData || RenderData->LODRenderData.IsEmpty() || RenderData->LODRenderData[0].GetNumVertices() == 0)
			{
				OnDone(TEXT("The skeletal mesh build made no render data to export."), Out);
				return;
			}
			if (!GltfReadsSkinWeights(RenderData->LODRenderData[0]))
			{
				// What the note said of the skin no longer holds: the .glb has none.
				Out.Warnings.Remove(RigNote);
				Out.Warnings.Add(TEXT("The rig uses bones past the 256th in a layout Unreal's glTF exporter reads wrong, so the .glb has no skeleton. The next mesh op still gets the bones and weights."));
				bStatic = true;
			}
		}
		else
		{
			Outcome = EGeometryScriptOutcomePins::Failure;
		}
	}
	if (bStatic)
	{
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UStaticMesh::StaticClass(), FName(*FPaths::GetBaseFilename(Out.GlbPath)));
		UStaticMesh* Static = NewObject<UStaticMesh>(GetTransientPackage(), Name, RF_Transient);
		Output.Reset(Static);
		// The .glb is exported from the render data, which the build welds. Keep it
		// as exact as the source: full precision UVs and tangents, and no generated
		// lightmap UV channel.
		Static->SetNumSourceModels(1);
		FMeshBuildSettings& Build = Static->GetSourceModel(0).BuildSettings;
		Build.bUseFullPrecisionUVs = true;
		Build.bUseHighPrecisionTangentBasis = true;
		Build.bGenerateLightmapUVs = false;
		// Keep degenerate triangles, so the .glb has exactly the mesh's triangles and
		// a later call can match the sidecar against it.
		Build.bRemoveDegenerates = false;

		FGeometryScriptCopyMeshToAssetOptions Options;
		Options.bEmitTransaction = false; // a transient mesh; keep it out of the editor's undo history
		Options.bEnableRecomputeNormals = false;
		Options.bEnableRecomputeTangents = !bKeepTangents;
		Options.bEnableRemoveDegenerates = false;
		Options.bReplaceMaterials = true;
		Options.NewMaterials = Materials;
		Options.NewMaterialSlotNames = SlotNames;
		UGeometryScriptLibrary_StaticMeshFunctions::CopyMeshToStaticMesh(
			Mesh, Static, Options, WriteLOD, Outcome, /*bUseSectionMaterials*/ false, Debug);
	}
	if (Outcome != EGeometryScriptOutcomePins::Success)
	{
		OnDone(TEXT("Could not build the output mesh. ") + DebugText(Debug, MessagesBefore), Out);
		return;
	}
	Out.BuildMs = MsSince(BuildStart);

	// The mesh came from a .glb, where vertex colors are colors, or an op set
	// them. Export them unless there are none or all are white, which would
	// only add a COLOR_0 that changes nothing.
	bool bHasVertexColors = false;
	Mesh->ProcessMesh([&bHasVertexColors](const UE::Geometry::FDynamicMesh3& M)
	{
		const UE::Geometry::FDynamicMeshColorOverlay* Colors = M.HasAttributes() ? M.Attributes()->PrimaryColors() : nullptr;
		if (!Colors)
		{
			return;
		}
		for (const int32 Element : Colors->ElementIndicesItr())
		{
			if (!Colors->GetElement(Element).Equals(FVector4f::One(), 1e-3f))
			{
				bHasVertexColors = true;
				return;
			}
		}
	});

	const double ExportStart = FPlatformTime::Seconds();
	FString Error;
	if (!ExportMeshToGlb(Output.Get(), Out.GlbPath, Error, bHasVertexColors))
	{
		OnDone(TEXT("glTF export failed: ") + Error, Out);
		return;
	}
	Out.ExportMs = MsSince(ExportStart);

	// File the sidecar under the GLB's content hash, so a later call finds it
	// from the GLB alone.
	BeginMeshWork();
	Async(EAsyncExecution::ThreadPool, [Mesh, MaterialCount = Materials.Num(), Out, OnDone = MoveTemp(OnDone)]() mutable
	{
		Mesh->ProcessMesh([&Out, MaterialCount](const UE::Geometry::FDynamicMesh3& M)
		{
			Out.SidecarPath = FileMeshSidecar(Out.GlbPath, M, MaterialCount);
		});
		if (Out.SidecarPath.IsEmpty())
		{
			Out.Warnings.Add(TEXT("Could not file the mesh sidecar; the next op will start from the GLB."));
		}
		AsyncTask(ENamedThreads::GameThread, [Out = MoveTemp(Out), OnDone = MoveTemp(OnDone)]() { OnDone(FString(), Out); });
		EndMeshWork();
	});
}
}
