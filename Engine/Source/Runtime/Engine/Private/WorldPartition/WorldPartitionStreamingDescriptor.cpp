// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/WorldPartitionStreamingDescriptor.h"

#if WITH_EDITOR

#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionRuntimeCell.h"
#include "WorldPartition/WorldPartitionRuntimeHash.h"
#include "WorldPartition/WorldPartitionRuntimeSpatialHash.h"
#include "WorldPartition/WorldPartitionRuntimeCellDataSpatialHash.h"
#include "WorldPartition/WorldPartitionLog.h"
#include "WorldPartition/WorldPartitionUtils.h"
#include "WorldPartition/RuntimeHashSet/WorldPartitionRuntimeHashSet.h"
#include "WorldPartition/RuntimeHashSet/RuntimePartitionLHGrid.h"
#include "WorldPartition/WorldPartitionRuntimeLevelStreamingCell.h"
#include "WorldPartition/DataLayer/DataLayerManager.h"
#include "WorldPartition/DataLayer/ExternalDataLayerManager.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Editor.h"
#include "String/Join.h"
#include "Misc/AsciiSet.h"
#include "Misc/HierarchicalLogArchive.h"

static FAutoConsoleCommand GenerateStreamingDescriptorCmd(
	TEXT("wp.editor.GenerateStreamingDescriptor"),
	TEXT("Generate the streaming descriptor for the current world in the speficied file."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() == 1)
		{
			if (UWorld* World = GEditor->GetEditorWorldContext().World())
			{
				if (!World->IsGameWorld())
				{
					// An empty file would read as a world without streaming cells
					FWorldPartitionStreamingDescriptor StreamingDescriptor;
					if (!FWorldPartitionStreamingDescriptor::GenerateStreamingDescriptor(World, StreamingDescriptor))
					{
						UE_LOGF(LogWorldPartition, Error, "wp.editor.GenerateStreamingDescriptor: generation failed for '%ls', '%ls' not written.", *World->GetName(), *Args[0]);
					}
					else if (FArchive* LogFile = IFileManager::Get().CreateFileWriter(*Args[0]))
					{
						{				
							FHierarchicalLogArchive HierarchicalLogAr(*LogFile);
							StreamingDescriptor.DumpStateLog(HierarchicalLogAr);
						}
						LogFile->Close();
						delete LogFile;
					}
				}
			}
		}
	})
);

namespace UE::Private::WorldPartition
{

template <typename CharType>
static void AppendCsvEscaped(FUtf8StringBuilderBase& Out, TStringView<CharType> Value)
{
	static constexpr FAsciiSet EscapeChars(",\"\n\r");
	if (!FAsciiSet::HasAny(Value, EscapeChars))
	{
		Out << Value;
		return;
	}

	static constexpr FAsciiSet QuoteChar("\"");
	Out << '"';

	while (!Value.IsEmpty())
	{
		TStringView<CharType> Verbatim = FAsciiSet::FindPrefixWithout(Value, QuoteChar);
		Out << Verbatim;
		Value.RightChopInline(Verbatim.Len());

		TStringView<CharType> Quotes = FAsciiSet::FindPrefixWith(Value, QuoteChar);
		for (int32 Index = 0; Index < Quotes.Len(); ++Index)
		{
			Out << '"' << '"';
		}
		Value.RightChopInline(Quotes.Len());
	}

	Out << '"';
}

static void AppendCsvEscaped(FUtf8StringBuilderBase& Out, FName Value)
{
	AppendCsvEscaped(Out, WriteToUtf8String<FName::StringBufferSize>(Value).ToView());
}

static void AppendCsvEscaped(FUtf8StringBuilderBase& Out, TConstArrayView<FName> Names, UTF8CHAR Delimiter)
{
	AppendCsvEscaped(Out, WriteToUtf8String<4096>(UE::String::Join(Names, Delimiter)).ToView());
}

static void ResolveCellDataLayers(TArrayView<FName> DataLayerNames, UDataLayerManager* DataLayerManager, EWorldPartitionDataLayersLogicOperator LogicOp, bool& bOutInitiallyLoaded)
{
	if (!DataLayerManager)
	{
		bOutInitiallyLoaded = true;
		return;
	}

	bool bAnyResolved = false;
	bool bAnyLoaded = false;
	bool bAllLoaded = true;

	for (FName& DataLayerName : DataLayerNames)
	{
		if (const UDataLayerInstance* DataLayerInstance = DataLayerManager->GetDataLayerInstanceFromName(DataLayerName))
		{
			const bool bLayerLoaded = (DataLayerInstance->GetInitialRuntimeState() != EDataLayerRuntimeState::Unloaded);
			bAnyResolved = true;
			bAnyLoaded |= bLayerLoaded;
			bAllLoaded &= bLayerLoaded;
			DataLayerName = *DataLayerInstance->GetDataLayerShortName();
		}
	}

	bOutInitiallyLoaded = !bAnyResolved
		|| (LogicOp == EWorldPartitionDataLayersLogicOperator::And ? bAllLoaded : bAnyLoaded);
}

}

void FWorldPartitionStreamingDescriptor::WriteStreamingCellsCsv(FArchive& Ar) const
{
	struct FCellRow
	{
		const FWorldPartitionStreamingDescriptorGrid& Grid;
		const FWorldPartitionStreamingDescriptorCell& Cell;
		FVector Position;
		FBox Bounds;
	};

	struct FCellColumn
	{
		FUtf8StringView Header;
		void (*Emit)(FUtf8StringBuilderBase&, const FCellRow&);
	};

	static const FCellColumn Columns[] =
	{
		{ UTF8TEXTVIEW("PackageName"),               [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { UE::Private::WorldPartition::AppendCsvEscaped(Out, Row.Cell.CellPackage); } },
		{ UTF8TEXTVIEW("DebugName"),                 [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { UE::Private::WorldPartition::AppendCsvEscaped(Out, FStringView(Row.Cell.DebugName)); } },
		{ UTF8TEXTVIEW("GridName"),                  [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { UE::Private::WorldPartition::AppendCsvEscaped(Out, Row.Grid.Name); } },
		{ UTF8TEXTVIEW("CellSize"),                  [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Grid.CellSize; } },
		{ UTF8TEXTVIEW("LoadingRange"),              [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Grid.LoadingRange; } },
		{ UTF8TEXTVIEW("IsSpatiallyLoaded"),         [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << (Row.Cell.bIsSpatiallyLoaded ? '1' : '0'); } },
		{ UTF8TEXTVIEW("IsAlwaysLoaded"),            [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << (Row.Cell.bIsAlwaysLoaded ? '1' : '0'); } },
		{ UTF8TEXTVIEW("IsHLOD"),                    [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << (Row.Cell.bIsHLOD ? '1' : '0'); } },
		{ UTF8TEXTVIEW("NumDataLayers"),             [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Cell.DataLayers.Num(); } },
		{ UTF8TEXTVIEW("DataLayers"),                [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { UE::Private::WorldPartition::AppendCsvEscaped(Out, Row.Cell.DataLayers, ';'); } },
		{ UTF8TEXTVIEW("DataLayersInitiallyLoaded"), [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << (Row.Cell.bDataLayersInitiallyLoaded ? '1' : '0'); } },
		{ UTF8TEXTVIEW("HasContentBundle"),          [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << (Row.Cell.ContentBundleID.IsValid() ? '1' : '0'); } },
		{ UTF8TEXTVIEW("PosX"),                      [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Position.X; } },
		{ UTF8TEXTVIEW("PosY"),                      [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Position.Y; } },
		{ UTF8TEXTVIEW("PosZ"),                      [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Position.Z; } },
		{ UTF8TEXTVIEW("BoundsMinX"),                [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Bounds.Min.X; } },
		{ UTF8TEXTVIEW("BoundsMinY"),                [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Bounds.Min.Y; } },
		{ UTF8TEXTVIEW("BoundsMinZ"),                [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Bounds.Min.Z; } },
		{ UTF8TEXTVIEW("BoundsMaxX"),                [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Bounds.Max.X; } },
		{ UTF8TEXTVIEW("BoundsMaxY"),                [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Bounds.Max.Y; } },
		{ UTF8TEXTVIEW("BoundsMaxZ"),                [](FUtf8StringBuilderBase& Out, const FCellRow& Row) { Out << Row.Bounds.Max.Z; } }
	};
	constexpr int32 NumColumns = UE_ARRAY_COUNT(Columns);

	// UTF-8 + Serialize rather than Ar.Logf, which casts each TCHAR to ANSI and corrupts non-ASCII.
	TUtf8StringBuilder<4096> Line;
	Line << UE::String::JoinBy(Columns, &FCellColumn::Header, ',') << '\n';
	Ar.Serialize(Line.GetData(), Line.Len());

	for (const FWorldPartitionStreamingDescriptorGrid& Grid : StreamingGrids)
	{
		for (const FWorldPartitionStreamingDescriptorCell& Cell : Grid.StreamingCells)
		{
			const FBox RowBounds = Cell.Bounds.IsValid ? Cell.Bounds : FBox(ForceInit);
			const FCellRow Row{ Grid, Cell, RowBounds.GetCenter(), RowBounds };

			Line.Reset();
			for (int32 ColumnIndex = 0; ColumnIndex < NumColumns; ++ColumnIndex)
			{
				if (ColumnIndex > 0)
				{
					Line << ',';
				}
				Columns[ColumnIndex].Emit(Line, Row);
			}
			Line << '\n';
			Ar.Serialize(Line.GetData(), Line.Len());
		}
	}
}

void FWorldPartitionStreamingDescriptorActor::DumpStateLog(FHierarchicalLogArchive& Ar)
{
	UE_SCOPED_INDENT_LOG_ARCHIVE(Ar.PrintIndent(*Path.ToString()));
	
	if (BaseClass.IsValid())
	{
		Ar.Printf(TEXT("  Base Class: %s"), *BaseClass.ToString());
	}

	Ar.Printf(TEXT("Native Class: %s"), *NativeClass.ToString());
	Ar.Printf(TEXT("     Package: %s"), *Package.ToString());
}

void FWorldPartitionStreamingDescriptorCell::DumpStateLog(FHierarchicalLogArchive& Ar)
{
	Ar.Printf(TEXT("          Bounds: %s"), *Bounds.ToString());
	Ar.Printf(TEXT("   Always Loaded: %s"), bIsAlwaysLoaded ? TEXT("1" : TEXT("0")));
	Ar.Printf(TEXT("Spatially Loaded: %s"), bIsSpatiallyLoaded ? TEXT("1" : TEXT("0")));

	if (DataLayers.Num())
	{
		UE_SCOPED_INDENT_LOG_ARCHIVE(Ar.PrintfIndent(TEXT("Data Layers:")));
		for (FName DataLayer : DataLayers)
		{
			Ar.Print(*DataLayer.ToString());
		}
	}

	if (Actors.Num())
	{
		UE_SCOPED_INDENT_LOG_ARCHIVE(Ar.PrintfIndent(TEXT("Actors:")));
		for (FWorldPartitionStreamingDescriptorActor& Actor : Actors)
		{
			Actor.DumpStateLog(Ar);
		}
	}
}

void FWorldPartitionStreamingDescriptorGrid::DumpStateLog(FHierarchicalLogArchive& Ar)
{
	UE_SCOPED_INDENT_LOG_ARCHIVE(Ar.PrintIndent(*Name.ToString()));

	Ar.Printf(TEXT("       Bounds: %s"), *Bounds.ToString());
	Ar.Printf(TEXT("    Cell Size: %d"), CellSize);
	Ar.Printf(TEXT("Loading Range: %d"), LoadingRange);

	if (StreamingCells.Num())
	{
		UE_SCOPED_INDENT_LOG_ARCHIVE(Ar.PrintfIndent(TEXT("Streaming Cells:")));
		for (FWorldPartitionStreamingDescriptorCell& StreamingCell : StreamingCells)
		{
			StreamingCell.DumpStateLog(Ar);
		}
	}
}

void FWorldPartitionStreamingDescriptor::DumpStateLog(FHierarchicalLogArchive& Ar)
{
	UE_SCOPED_INDENT_LOG_ARCHIVE(Ar.PrintfIndent(TEXT("Streaming Grids:")));

	for (FWorldPartitionStreamingDescriptorGrid& StreamingGrid : StreamingGrids)
	{
		StreamingGrid.DumpStateLog(Ar);
	}
}

bool FWorldPartitionStreamingDescriptor::GenerateStreamingDescriptor(UWorld* InWorld, FWorldPartitionStreamingDescriptor& OutStreamingDescriptor, const FStreamingDescriptorParams& InParams)
{
	check(InWorld);

	if (UWorldPartition* WorldPartition = InWorld->GetWorldPartition())
	{
		// Flushing streaming after a refused simulation would tear down the streaming that is already generated, as for Play In Editor
		FText Reason;
		if (!FWorldPartitionUtils::FSimulateCookedSession::CanSimulateCook(WorldPartition, Reason))
		{
			UE_LOGF(LogWorldPartition, Warning, "Can't generate the streaming descriptor of '%ls': %ls", *InWorld->GetName(), *Reason.ToString());
			return false;
		}

		FWorldPartitionUtils::FSimulateCookSessionParams Params;
		Params.FilteredClasses = InParams.FilteredClasses;
		FWorldPartitionUtils::FSimulateCookedSession SimulateCookedSession(InWorld, Params);

		const bool bResult = SimulateCookedSession.IsValid() && BuildFromRuntimeHash(WorldPartition, OutStreamingDescriptor);
		WorldPartition->FlushStreaming();
		return bResult;
	}

	return false;
}

bool FWorldPartitionStreamingDescriptor::BuildFromRuntimeHash(UWorldPartition* WorldPartition, FWorldPartitionStreamingDescriptor& OutStreamingDescriptor)
{
	if (WorldPartition && WorldPartition->RuntimeHash)
	{
		UDataLayerManager* DataLayerManager = WorldPartition->GetDataLayerManager();
		const EWorldPartitionDataLayersLogicOperator LogicOp = WorldPartition->GetDataLayersLogicOperator();
		TMap<FName, FWorldPartitionStreamingDescriptorGrid> StreamingGrids;

		if (const UWorldPartitionRuntimeSpatialHash* RuntimeSpatialHash = Cast<UWorldPartitionRuntimeSpatialHash>(WorldPartition->RuntimeHash))
		{
			RuntimeSpatialHash->ForEachStreamingGrid([&StreamingGrids](const FSpatialHashStreamingGrid& SpatialHashStreamingGrid)
			{
				FWorldPartitionStreamingDescriptorGrid& StreamingGrid = StreamingGrids.Add(SpatialHashStreamingGrid.GridName);
				StreamingGrid.Name = SpatialHashStreamingGrid.GridName;
				StreamingGrid.Bounds = SpatialHashStreamingGrid.WorldBounds;
				StreamingGrid.CellSize = SpatialHashStreamingGrid.CellSize;
				StreamingGrid.LoadingRange = SpatialHashStreamingGrid.LoadingRange;
			});

			for (const TWeakObjectPtr<URuntimeHashExternalStreamingObjectBase>& InjectedExternalStreamingObject : RuntimeSpatialHash->InjectedExternalStreamingObjects)
			{
				if (InjectedExternalStreamingObject.IsValid())
				{
					URuntimeSpatialHashExternalStreamingObject* ExternalStreamingObject = CastChecked<URuntimeSpatialHashExternalStreamingObject>(InjectedExternalStreamingObject.Get());
					
					for (FSpatialHashStreamingGrid& SpatialHashGrid : ExternalStreamingObject->StreamingGrids)
					{
						FWorldPartitionStreamingDescriptorGrid& StreamingGrid = StreamingGrids.FindOrAdd(SpatialHashGrid.GridName);
						StreamingGrid.ExternalStreamingObjects.AddUnique(ExternalStreamingObject->GetPackagePathToCreate());
					}					
				}
			}

			WorldPartition->RuntimeHash->ForEachStreamingCells([&StreamingGrids, DataLayerManager, LogicOp](const UWorldPartitionRuntimeCell* Cell)
			{
				UWorldPartitionRuntimeCellDataSpatialHash* CellDataSpatialHash = CastChecked<UWorldPartitionRuntimeCellDataSpatialHash>(Cell->RuntimeCellData);
				FWorldPartitionStreamingDescriptorGrid& StreamingGrid = StreamingGrids.FindChecked(CellDataSpatialHash->GridName);
				FWorldPartitionStreamingDescriptorCell& StreamingCell = *new(StreamingGrid.StreamingCells) FWorldPartitionStreamingDescriptorCell;
				StreamingCell.Bounds = Cell->GetCellBounds();
				StreamingCell.ContentBounds = Cell->GetContentBounds();
				StreamingCell.bIsAlwaysLoaded = Cell->IsAlwaysLoaded();
				StreamingCell.bIsSpatiallyLoaded = Cell->IsSpatiallyLoaded();
				StreamingCell.bIsHLOD = Cell->GetIsHLOD();
				StreamingCell.ContentBundleID = Cell->GetContentBundleID();
				StreamingCell.CellPackage = Cell->GetLevelPackageName();
				StreamingCell.DebugName = Cell->GetDebugName();

				StreamingCell.DataLayers = Cell->GetDataLayers();

				UE::Private::WorldPartition::ResolveCellDataLayers(StreamingCell.DataLayers, DataLayerManager, LogicOp, StreamingCell.bDataLayersInitiallyLoaded);

				const UWorldPartitionRuntimeLevelStreamingCell* LevelStreamingCell = CastChecked<const UWorldPartitionRuntimeLevelStreamingCell>(Cell);
				const TArray<FWorldPartitionRuntimeCellObjectMapping>& CellPackages = LevelStreamingCell->GetPackages();

				TArray<FWorldPartitionStreamingDescriptorActor> Actors;
				StreamingCell.Actors.Reserve(CellPackages.Num());

				for (const FWorldPartitionRuntimeCellObjectMapping& CellPackage : CellPackages)
				{
					// Editor references of an actor are only loaded with the cell in the editor, a cook leaves them out
					if (CellPackage.bIsEditorOnly)
					{
						continue;
					}

					FWorldPartitionStreamingDescriptorActor& StreaminActor = StreamingCell.Actors.AddDefaulted_GetRef();
					StreaminActor.BaseClass = CellPackage.BaseClass; 
					StreaminActor.NativeClass = CellPackage.NativeClass;
					StreaminActor.Path = CellPackage.Path.ToString();
					StreaminActor.Package = CellPackage.Package;
					StreaminActor.ActorGuid = CellPackage.ActorInstanceGuid;
				}

				return true;
			});
		}
		else if (const UWorldPartitionRuntimeHashSet* RuntimeHashSet = Cast<UWorldPartitionRuntimeHashSet>(WorldPartition->RuntimeHash))
		{
			TArray<const FRuntimePartitionStreamingData*> StreamingDataList;

			for (const FRuntimePartitionStreamingData& StreamingData : RuntimeHashSet->RuntimeStreamingData)
			{
				StreamingDataList.Add(&StreamingData);
			}

			for (const TWeakObjectPtr<URuntimeHashExternalStreamingObjectBase>& InjectedExternalStreamingObject : RuntimeHashSet->InjectedExternalStreamingObjects)
			{
				if (InjectedExternalStreamingObject.IsValid())
				{
					URuntimeHashSetExternalStreamingObject* ExternalStreamingObject = CastChecked<URuntimeHashSetExternalStreamingObject>(InjectedExternalStreamingObject.Get());

					for (const FRuntimePartitionStreamingData& StreamingData : ExternalStreamingObject->RuntimeStreamingData)
					{
						FWorldPartitionStreamingDescriptorGrid& StreamingGrid = StreamingGrids.FindOrAdd(StreamingData.Name);
						StreamingGrid.ExternalStreamingObjects.AddUnique(ExternalStreamingObject->GetPackagePathToCreate());

						StreamingDataList.Add(&StreamingData);
					}
				}
			}

			for (const FRuntimePartitionStreamingData* StreamingData : StreamingDataList)
			{
				FWorldPartitionStreamingDescriptorGrid& StreamingGrid = StreamingGrids.FindOrAdd(StreamingData->Name);

				if (StreamingGrid.Name.IsNone())
				{
					StreamingGrid.Name = StreamingData->Name;
					StreamingGrid.CellSize = 0;
					StreamingGrid.LoadingRange = StreamingData->LoadingRange;

					if (const FRuntimePartitionDesc* RuntimePartitionDesc = RuntimeHashSet->RuntimePartitions.FindByPredicate([PartitionName = StreamingData->Name](const FRuntimePartitionDesc& RuntimePartitionDesc) { return RuntimePartitionDesc.Name == PartitionName; }))
					{
						if (const URuntimePartitionLHGrid* LHGrid = Cast<URuntimePartitionLHGrid>(RuntimePartitionDesc->MainLayer))
						{
							StreamingGrid.CellSize = LHGrid->CellSize;
						}
					}
				}

				auto AddCells = [DataLayerManager, LogicOp, &StreamingGrid](const TArray<TObjectPtr<UWorldPartitionRuntimeCell>>& Cells)
				{
					for (const TObjectPtr<UWorldPartitionRuntimeCell>& Cell : Cells)
					{
						FWorldPartitionStreamingDescriptorCell& StreamingCell = *new(StreamingGrid.StreamingCells) FWorldPartitionStreamingDescriptorCell;

						StreamingCell.Bounds = Cell->GetCellBounds();
						StreamingCell.ContentBounds = Cell->GetContentBounds();
						StreamingCell.bIsAlwaysLoaded = Cell->IsAlwaysLoaded();
						StreamingCell.bIsSpatiallyLoaded = Cell->IsSpatiallyLoaded();
						StreamingCell.bIsHLOD = Cell->GetIsHLOD();
						StreamingCell.ContentBundleID = Cell->GetContentBundleID();
						StreamingCell.DataLayers = Cell->GetDataLayers();
						StreamingCell.CellPackage = Cell->GetLevelPackageName();
						StreamingCell.DebugName = Cell->GetDebugName();

						UE::Private::WorldPartition::ResolveCellDataLayers(StreamingCell.DataLayers, DataLayerManager, LogicOp, StreamingCell.bDataLayersInitiallyLoaded);

						const UWorldPartitionRuntimeLevelStreamingCell* LevelStreamingCell = CastChecked<const UWorldPartitionRuntimeLevelStreamingCell>(Cell);
						const TArray<FWorldPartitionRuntimeCellObjectMapping>& CellPackages = LevelStreamingCell->GetPackages();

						TArray<FWorldPartitionStreamingDescriptorActor> Actors;
						StreamingCell.Actors.Reserve(CellPackages.Num());

						for (const FWorldPartitionRuntimeCellObjectMapping& CellPackage : CellPackages)
						{
							// Editor references of an actor are only loaded with the cell in the editor, a cook leaves them out
							if (CellPackage.bIsEditorOnly)
							{
								continue;
							}

							FWorldPartitionStreamingDescriptorActor& StreaminActor = StreamingCell.Actors.AddDefaulted_GetRef();
							StreaminActor.BaseClass = CellPackage.BaseClass;
							StreaminActor.NativeClass = CellPackage.NativeClass;
							StreaminActor.Path = CellPackage.Path.ToString();
							StreaminActor.Package = CellPackage.Package;
							StreaminActor.ActorGuid = CellPackage.ActorInstanceGuid;
						}

						StreamingGrid.Bounds += StreamingCell.Bounds;
					}
				};

				AddCells(StreamingData->SpatiallyLoadedCells);
				AddCells(StreamingData->NonSpatiallyLoadedCells);
			}
		}

		StreamingGrids.GenerateValueArray(OutStreamingDescriptor.StreamingGrids);
		return true;
	}

	return false;
}

bool FWorldPartitionStreamingDescriptor::GenerateWorldPluginPackagesList(UWorld* InWorld, TMap<FName, TArray<FGeneratedPackage>>& OutPluginPackages)
{
	FWorldPartitionStreamingDescriptor Descriptor;
	if (!FWorldPartitionStreamingDescriptor::GenerateStreamingDescriptor(InWorld, Descriptor))
	{
		return false;
	}

	for (FWorldPartitionStreamingDescriptorGrid& Grid : Descriptor.StreamingGrids)
	{
		for (FWorldPartitionStreamingDescriptorCell& Cell : Grid.StreamingCells)
		{
			FName PluginName = FName(FPathViews::GetMountPointNameFromPath(Cell.CellPackage.ToString()));			
			FName PackageName = Cell.CellPackage;

			OutPluginPackages.FindOrAdd(PluginName).Add({PackageName, true});
		}

		for (FString& ExternalStreamingObject : Grid.ExternalStreamingObjects)
		{
			FName PluginName = FName(FPathViews::GetMountPointNameFromPath(ExternalStreamingObject));			
			FName PackageName = FName(ExternalStreamingObject);

			OutPluginPackages.FindOrAdd(PluginName).Add({PackageName, false});
		}
	}

	return true;
}


static FAutoConsoleCommand GenerateWorldPluginPackagesList(
	TEXT("wp.editor.GenerateWorldPluginPackagesList"),
	TEXT("Generate the world plugin package list for the current world in the speficied file."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() == 1)
		{
			if (UWorld* World = GEditor->GetEditorWorldContext().World())
			{
				if (!World->IsGameWorld())
				{
					// An empty file would read as a world without generated packages
					TMap<FName, TArray<FWorldPartitionStreamingDescriptor::FGeneratedPackage>> PluginsPackageList;
					if (!FWorldPartitionStreamingDescriptor::GenerateWorldPluginPackagesList(World, PluginsPackageList))
					{
						UE_LOGF(LogWorldPartition, Error, "wp.editor.GenerateWorldPluginPackagesList: generation failed for '%ls', '%ls' not written.", *World->GetName(), *Args[0]);
					}
					else if (FArchive* LogFile = IFileManager::Get().CreateFileWriter(*Args[0]))
					{
						{
							FHierarchicalLogArchive Ar(*LogFile);

							for (TPair<FName, TArray<FWorldPartitionStreamingDescriptor::FGeneratedPackage>> PluginPackageList : PluginsPackageList)
							{
								UE_SCOPED_INDENT_LOG_ARCHIVE(Ar.PrintfIndent(TEXT("Plugin: %s"), *PluginPackageList.Key.ToString()));

								for (FWorldPartitionStreamingDescriptor::FGeneratedPackage& GeneratedPackage : PluginPackageList.Value)
								{
									Ar.Printf(TEXT("Package: %s, IsLevelPackage: %i"), *GeneratedPackage.PackagePathName.ToString(), GeneratedPackage.bIsLevelPackage);
								}
							}
						}
						LogFile->Close();
						delete LogFile;
					}
				}
			}
		}
	})
);

#endif