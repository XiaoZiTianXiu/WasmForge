// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimStructDebugProperties.h"

#include "AssetRegistry/AssetData.h"
#include "Common/ProviderLock.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "HAL/IConsoleManager.h"
#include "IAnimationProvider.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "IGameplayProvider.h"
#include "IRewindDebugger.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectAsTraceIdProxyArchiveReader.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"
#include "Serialization/MemoryReader.h"
#include "StructUtils/PropertyBag.h"
#include "TraceServices/Model/Frames.h"
#include "UAFAnimNodeProvider.h"
#include "UObject/StructOnScope.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFAnimStructDebugProperties"

namespace UE::UAF::Editor
{

bool IsLiveRecording()
{
	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	return RewindDebugger && RewindDebugger->IsPIESimulating() && RewindDebugger->IsRecording();
}

// Traced object ids resolve to the same asset (and the same class name) for the whole life of an
// analysis session, but the details panel re-runs the customization on every scrub frame. Cache both
// lookups so scrubbing stops reloading packages and re-locking the provider for data that never changes.
// The ids are only meaningful within one session, so everything is dropped when the session changes.
static const TraceServices::IAnalysisSession* GCachedSession = nullptr;
static TMap<uint64, TWeakObjectPtr<const UObject>> GResolvedAssetCache;
static TSet<uint64> GUnresolvableAssetIds;
static TMap<uint64, FText> GTypeNameCache;

static void ConditionallyResetTracedCaches()
{
	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	const TraceServices::IAnalysisSession* Session = RewindDebugger ? RewindDebugger->GetAnalysisSession() : nullptr;
	if (Session != GCachedSession)
	{
		GCachedSession = Session;
		GResolvedAssetCache.Reset();
		GUnresolvableAssetIds.Reset();
		GTypeNameCache.Reset();
	}
}

static const FUAFAnimStructDebugProperties* ExtractDebugProperties(const TSharedRef<IPropertyHandle>& StructPropertyHandle)
{
	void* StructData = nullptr;
	if (StructPropertyHandle->GetValueData(StructData) != FPropertyAccess::Success)
	{
		return nullptr;
	}
	return static_cast<const FUAFAnimStructDebugProperties*>(StructData);
}

static void AddTracedValueTextRow(IDetailChildrenBuilder& StructBuilder, FName PropertyName, const FText& ValueText)
{
	StructBuilder.AddCustomRow(FText::FromName(PropertyName))
		.NameContent()
		[
			SNew(STextBlock)
			.Text(FText::FromName(PropertyName))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		.ValueContent()
		[
			SNew(STextBlock)
			.Text(ValueText)
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];
}

// Adds a read-only asset-reference row (thumbnail + asset name + browse-to) for a
// traced object value. OnObjectChanged is intentionally a no-op: the value is trace
// data and is rebuilt from the provider on the next scrub.
static void AddTracedObjectRow(IDetailChildrenBuilder& StructBuilder, TSharedPtr<FAssetThumbnailPool> ThumbnailPool, FName PropertyName, const UObject* Asset)
{
	const FString ObjectPath = Asset ? Asset->GetPathName() : FString();

	StructBuilder.AddCustomRow(FText::FromName(PropertyName))
		.NameContent()
		[
			SNew(STextBlock)
			.Text(FText::FromName(PropertyName))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		.ValueContent()
		.MinDesiredWidth(250.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UObject::StaticClass())
			.ObjectPath(ObjectPath)
			.ThumbnailPool(ThumbnailPool)
			.DisplayThumbnail(true)
			.AllowClear(false)
			.OnObjectChanged_Lambda([](const FAssetData&) {})
		];
}

// Resolves a traced object id back to the loaded asset it referenced. Requires the
// gameplay provider read lock to be held by the caller (for GetObjectInfo).
static const UObject* ResolveTracedObject(const IGameplayProvider& GameplayProvider, uint64 TracedObjectId)
{
	ConditionallyResetTracedCaches();

	if (const TWeakObjectPtr<const UObject>* CachedAsset = GResolvedAssetCache.Find(TracedObjectId))
	{
		if (const UObject* Asset = CachedAsset->Get())
		{
			return Asset;
		}
		// The cached asset was garbage collected; fall through and resolve it again.
	}
	else if (GUnresolvableAssetIds.Contains(TracedObjectId))
	{
		// Known not to resolve; don't retry the failed package load on every scrub frame.
		return nullptr;
	}

	const FObjectInfo& AssetInfo = GameplayProvider.GetObjectInfo(TracedObjectId);
	const FString PackagePathString = FPackageName::ObjectPathToPackageName(FString(AssetInfo.PathName));

	const UObject* ResolvedAsset = nullptr;
	bool bPackageLoaded = false;
	if (AssetInfo.GetUObjectId() != 0)
	{
		if (UPackage* Package = LoadPackage(nullptr, ToCStr(PackagePathString), LOAD_NoRedirects))
		{
			Package->FullyLoad();
			const FString AssetName = FPaths::GetBaseFilename(AssetInfo.PathName);
			ResolvedAsset = FindObject<UObject>(Package, *AssetName);
			bPackageLoaded = true;
		}
	}

	if (!bPackageLoaded)
	{
		// fallback for unsaved assets
		ResolvedAsset = FindObject<UObject>(nullptr, AssetInfo.PathName);
	}

	if (ResolvedAsset)
	{
		GResolvedAssetCache.Add(TracedObjectId, ResolvedAsset);
	}
	else
	{
		GUnresolvableAssetIds.Add(TracedObjectId);
	}

	return ResolvedAsset;
}

// Resolves a traced object id to the class name of the object it was traced from
// (object info -> class id -> class info). Returns empty if it can't be resolved.
static FText GetTracedObjectTypeName(uint64 ObjectId)
{
	ConditionallyResetTracedCaches();

	if (const FText* CachedName = GTypeNameCache.Find(ObjectId))
	{
		return *CachedName;
	}

	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	if (RewindDebugger == nullptr)
	{
		return FText::GetEmpty();
	}

	const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();
	if (AnalysisSession == nullptr)
	{
		return FText::GetEmpty();
	}

	const IGameplayProvider* GameplayProvider = AnalysisSession->ReadProvider<IGameplayProvider>("GameplayProvider");
	if (GameplayProvider == nullptr)
	{
		return FText::GetEmpty();
	}

	FText TypeName;
	{
		TraceServices::FProviderReadScopeLock GameplayProviderReadScope(*GameplayProvider);
		const FObjectInfo& ObjectInfo = GameplayProvider->GetObjectInfo(ObjectId);
		const FClassInfo& ClassInfo = GameplayProvider->GetClassInfo(ObjectInfo.ClassId);
		TypeName = ClassInfo.DisplayName ? FText::FromString(ClassInfo.DisplayName) : FText::GetEmpty();
	}

	GTypeNameCache.Add(ObjectId, TypeName);
	return TypeName;
}

void FUAFAnimStructDebugPropertiesCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	const FUAFAnimStructDebugProperties* DebugProperties = ExtractDebugProperties(StructPropertyHandle);
	FText NameText = LOCTEXT("AnimStructHeaderUnknown", "Properties");
	if (DebugProperties)
	{
		const uint64 ObjectId = static_cast<uint64>(DebugProperties->Id);
		const FText TypeName = GetTracedObjectTypeName(ObjectId);
		NameText = TypeName.IsEmpty()
			? FText::FromString(FString::Printf(TEXT("%llu"), ObjectId))
			: TypeName;
	}

	HeaderRow
		.NameContent()
		[
			SNew(STextBlock)
			.Text(NameText)
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];
}

void FUAFAnimStructDebugPropertiesCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	const FStructProperty* StructProperty = CastField<FStructProperty>(StructPropertyHandle->GetProperty());
	if (StructProperty == nullptr || StructProperty->Struct != FUAFAnimStructDebugProperties::StaticStruct())
	{
		return;
	}

	const FUAFAnimStructDebugProperties* DebugProperties = ExtractDebugProperties(StructPropertyHandle);
	if (DebugProperties == nullptr)
	{
		return;
	}

	const uint64 NodeId = static_cast<uint64>(DebugProperties->Id);
	const uint64 GraphInstanceId = static_cast<uint64>(DebugProperties->GraphInstanceId);

	IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	if (RewindDebugger == nullptr)
	{
		return;
	}

	const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();
	if (AnalysisSession == nullptr)
	{
		return;
	}

	const IGameplayProvider* GameplayProvider = AnalysisSession->ReadProvider<IGameplayProvider>("GameplayProvider");
	const IAnimationProvider* AnimationProvider = AnalysisSession->ReadProvider<IAnimationProvider>("AnimationProvider");
	const FUAFAnimNodeProvider* UAFAnimNodeProvider = AnalysisSession->ReadProvider<FUAFAnimNodeProvider>("UAFAnimNodeProvider");
	if (GameplayProvider == nullptr || AnimationProvider == nullptr || UAFAnimNodeProvider == nullptr)
	{
		return;
	}

	const double CurrentScrubTime = RewindDebugger->CurrentTraceTime();

	bool bFrameFound;
	TraceServices::FFrame MarkerFrame;
	{
		TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
		const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(*AnalysisSession);
		bFrameFound = FrameProvider.GetFrameFromTime(TraceFrameType_Game, CurrentScrubTime, MarkerFrame);
	}

	if (!bFrameFound)
	{
		return;
	}

	StructScopes.Reset();

	TraceServices::FProviderReadScopeLock UAFProviderReadScope(*UAFAnimNodeProvider);
	const FAnimNodeValueTimelineData* ValueData = UAFAnimNodeProvider->GetAnimNodeValueTimelineData(GraphInstanceId);
	if (ValueData == nullptr)
	{
		return;
	}

	const TSharedPtr<FAssetThumbnailPool> ThumbnailPool = StructCustomizationUtils.GetThumbnailPool();

	TraceServices::FProviderReadScopeLock GameplayProviderReadScope(*GameplayProvider);
	TraceServices::FProviderReadScopeLock AnimationProviderReadScope(*AnimationProvider);

	ValueData->NodeValueTimeline.EnumerateEvents(MarkerFrame.StartTime, MarkerFrame.EndTime,
		[this, &StructBuilder, GameplayProvider, AnimationProvider, ThumbnailPool, NodeId](double InStartTime, double InEndTime, uint32 InDepth, const FAnimNodeValueData& NodeValueData)
		{
			if (NodeValueData.NodeId != NodeId)
			{
				return TraceServices::EEventEnumerate::Continue;
			}

			const FName PropertyName = AnimationProvider->GetName(NodeValueData.NameId);

			switch (static_cast<EPropertyBagPropertyType>(NodeValueData.Type))
			{
			case EPropertyBagPropertyType::Bool:
				if (ensure(NodeValueData.Value.Num() == sizeof(bool)))
				{
					const bool bValue = *reinterpret_cast<const bool*>(NodeValueData.Value.GetData());
					AddTracedValueTextRow(StructBuilder, PropertyName, bValue ? LOCTEXT("TracedValueTrue", "true") : LOCTEXT("TracedValueFalse", "false"));
				}
				break;
			case EPropertyBagPropertyType::Double:
				if (ensure(NodeValueData.Value.Num() == sizeof(double)))
				{
					const double Value = *reinterpret_cast<const double*>(NodeValueData.Value.GetData());
					AddTracedValueTextRow(StructBuilder, PropertyName, FText::FromString(FString::SanitizeFloat(Value)));
				}
				break;
			case EPropertyBagPropertyType::Object:
				if (ensure(NodeValueData.Value.Num() == sizeof(uint64)))
				{
					const uint64 TracedObjectId = *reinterpret_cast<const uint64*>(NodeValueData.Value.GetData());
					const UObject* Asset = ResolveTracedObject(*GameplayProvider, TracedObjectId);
					AddTracedObjectRow(StructBuilder, ThumbnailPool, PropertyName, Asset);
				}
				break;
			case EPropertyBagPropertyType::Enum:
			case EPropertyBagPropertyType::Name:
			case EPropertyBagPropertyType::String:
				if (ensure(NodeValueData.Value.Num() == sizeof(uint32)))
				{
					// Enums FNames and Strings are traced as Name Ids in the AnimationProvider
					TArray<uint8> ValueArray(NodeValueData.Value.GetData(), NodeValueData.Value.Num());
					FMemoryReader Reader(ValueArray);
					uint32 EnumId;
					Reader << EnumId;
					const TCHAR* EnumString = AnimationProvider->GetName(EnumId);
					AddTracedValueTextRow(StructBuilder, PropertyName, FText::FromStringView(EnumString));
				}
				break;
			case EPropertyBagPropertyType::Int64:
				if (ensure(NodeValueData.Value.Num() == sizeof(int64)))
				{
					const int64 Value = *reinterpret_cast<const int64*>(NodeValueData.Value.GetData());
					AddTracedValueTextRow(StructBuilder, PropertyName, FText::AsNumber(Value));
				}
				break;
			case EPropertyBagPropertyType::Struct:
				if (NodeValueData.StructTypeId != 0)
				{
					const FClassInfo& StructInfo = GameplayProvider->GetClassInfo(NodeValueData.StructTypeId);
					if (UStruct* StructType = FindObject<UScriptStruct>(nullptr, StructInfo.PathName))
					{
						TSharedRef<FStructOnScope> Scope = MakeShared<FStructOnScope>(StructType);
						TArray<uint8> ValueArray(NodeValueData.Value.GetData(), NodeValueData.Value.Num());
						FMemoryReader StructReader(ValueArray);
						FObjectAsTraceIdProxyArchiveReader Reader(StructReader, GameplayProvider);
						StructType->SerializeBin(Reader, Scope->GetStructMemory());
						
						// Retain the scope: AddExternalStructure references this memory, so it must
						// outlive this call.
						StructScopes.Add(Scope);
						if (IDetailPropertyRow* Row = StructBuilder.AddExternalStructure(Scope))
						{
							Row->DisplayName(FText::FromName(PropertyName));
						}
					}
				}
				break;
			default:
				break;
			}

			return TraceServices::EEventEnumerate::Continue;
		});
}

}

#undef LOCTEXT_NAMESPACE
