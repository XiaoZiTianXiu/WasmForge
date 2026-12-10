// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindUSDImport.h"
#include "DynamicWindLog.h"
#include "DynamicWindImportData.h"
#include "DynamicWindSkeletalData.h"
#include "Engine/SkeletalMesh.h"
#include "Interfaces/IPluginManager.h"
#include "InterchangeProjectSettings.h"
#include "InterchangeSceneNode.h"
#include "InterchangeSkeletalMeshFactoryNode.h"
#include "InterchangeSkeletalMeshLodDataNode.h"
#include "InterchangeSkeletonFactoryNode.h"
#include "JsonObjectConverter.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Nodes/InterchangeBaseNodeContainer.h"
#include "Nodes/InterchangeUserDefinedAttribute.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"

#if USE_USD_SDK
#include "InterchangeUsdTranslator.h"
#include "SchemaHandlers/HandlerAccumulatedInfo.h"
#include "SchemaHandlers/SchemaHandler.h"
#include "SchemaHandlers/SchemaHandlerRegistry.h"
#include "SchemaHandlers/SchemaHandlerUtils.h"
#include "UnrealUSDWrapper.h"
#include "USDErrorUtils.h"
#include "UsdWrappers/SdfPath.h"
#include "UsdWrappers/UsdAttribute.h"
#include "UsdWrappers/UsdPrim.h"
#include "UsdWrappers/UsdStage.h"
#include "UsdWrappers/VtValue.h"
#endif // USE_USD_SDK

#define LOCTEXT_NAMESPACE "DynamicWindUSDImport"

namespace DynamicWind::USD
{

namespace Tokens
{
	static const FString SkeletonAPI_0 					= TEXT("DynamicWindSkeletonAPI");
	static const FString SkeletonAPI_1 					= TEXT("DynamicWindSkeletonAPI_1");
	static const FString SimulationGroupAPI 			= TEXT("DynamicWindSimulationGroupAPI");
	static const FString SimulationGroupNamespace 		= TEXT("unreal:dynamicWind:simulationGroup");

	// Shared by DynamicWindSkeletonAPI and DynamicWindSkeletonAPI_1
	static const FString JointNames 					= TEXT("unreal:dynamicWind:jointNames");
	static const FString IsGroundCover 					= TEXT("unreal:dynamicWind:isGroundCover");
	static const FString GustAttenuation 				= TEXT("unreal:dynamicWind:gustAttenuation");

	// DynamicWindSkeletonAPI
	static const FString JointSimulationGroups 			= TEXT("unreal:dynamicWind:jointSimulationGroups");
	static const FString SimulationGroupInfluences 		= TEXT("unreal:dynamicWind:simulationGroupInfluences");
	static const FString SimulationGroupNumInfluences 	= TEXT("unreal:dynamicWind:simulationGroupNumInfluences");
	static const FString SimulationGroupShiftTops 		= TEXT("unreal:dynamicWind:simulationGroupShiftTops");
	static const FString TrunkSimulationGroups 			= TEXT("unreal:dynamicWind:trunkSimulationGroups");

	// DynamicWindSkeletonAPI_1
	static const FString JointSimulationGroupNames 		= TEXT("unreal:dynamicWind:jointSimulationGroupNames");
	static const FString JointSegmentLengths 			= TEXT("unreal:dynamicWind:jointSegmentLengths");
	static const FString JointSampleCounts 				= TEXT("unreal:dynamicWind:jointSampleCounts");
	static const FString JointRadiusSamples 			= TEXT("unreal:dynamicWind:jointRadiusSamples");
	static const FString JointSampleDistances 			= TEXT("unreal:dynamicWind:jointSampleDistances");

	/**
	 * Not USD attributes. Every translated Skeleton prim's scene node gets SkeletonPrimPath, so the post-import pipeline
	 * can match it back up with the skeleton factory node (the skeleton's root joint node isn't parented under the
	 * Skeleton prim's scene node), and can tell "translated without DynamicWind data" apart from "never translated by
	 * this handler". ImportDataJson is only added when the prim has DynamicWind data, so the pipeline doesn't need to
	 * know which schema version it came from.
	 */
	static const FString SkeletonPrimPath 				= TEXT("unreal:dynamicWind:skeletonPrimPath");
	static const FString ImportDataJson 				= TEXT("unreal:dynamicWind:importDataJson");

	/** Package metadata key marking DynamicWindSkeletalData that was last created or updated by USD import */
	static const TCHAR* ImportedFromUSDMetaData 		= TEXT("DynamicWind.ImportedFromUSD");
}

#if USE_USD_SDK

namespace Internal
{
	FString SkeletonSchemaHandlerName;
	FDelegateHandle OnPostEngineInitHandle;

	/*
	 * Typed attribute reads. FUsdAttribute::Get<T>() reports success even when the stored value isn't a T (yielding a
	 * default-constructed value), and the attribute's type name comes from the schema definition rather than from what
	 * was authored, so these read the raw value and check the type it actually holds. They accept the common numeric
	 * alternatives (e.g. double where float is expected, as Python often authors) and warn on anything else. They
	 * return false if the attribute doesn't exist, has no value, or holds an unexpected type.
	 */

	bool ReadHeldValue(const UE::FUsdPrim& Prim, const FString& AttributeName, UE::FUsdAttribute& OutAttribute, UE::FVtValue& OutValue, FString& OutHeldType)
	{
		OutAttribute = Prim.GetAttribute(*AttributeName);
		if (!OutAttribute || !OutAttribute.Get(OutValue) || OutValue.IsEmpty())
		{
			return false;
		}
		OutHeldType = OutValue.GetTypeName();
		return true;
	}

	/** Held type names of arrays are templated, and their element type may be namespace qualified (e.g. "VtArray<pxr::TfToken>") */
	bool IsArrayOf(const UE::FVtValue& Value, const FString& HeldType, const TCHAR* ElementType)
	{
		return Value.IsArrayValued()
			&& (HeldType.EndsWith(FString::Printf(TEXT("<%s>"), ElementType), ESearchCase::CaseSensitive)
				|| HeldType.EndsWith(FString::Printf(TEXT(":%s>"), ElementType), ESearchCase::CaseSensitive));
	}

	void WarnUnexpectedType(const UE::FUsdAttribute& Attribute, const FString& HeldType, const TCHAR* ExpectedType)
	{
		USD_LOG_USERWARNING(FText::Format(
			LOCTEXT("UnexpectedAttributeType", "Attribute '{0}' holds a value of type '{1}', but DynamicWind expects '{2}'. Its value will be ignored."),
			FText::FromString(Attribute.GetPath().GetString()),
			FText::FromString(HeldType),
			FText::FromString(ExpectedType)
		));
	}

	/** NaN and infinity aren't meaningful wind settings, and don't survive the JSON round trip to the pipeline */
	bool CheckFinite(const UE::FUsdAttribute& Attribute, TConstArrayView<float> Values)
	{
		for (float Value : Values)
		{
			if (!FMath::IsFinite(Value))
			{
				USD_LOG_USERWARNING(FText::Format(
					LOCTEXT("NonFiniteAttributeValue", "Attribute '{0}' holds a NaN or infinite value. Its value will be ignored."),
					FText::FromString(Attribute.GetPath().GetString())
				));
				return false;
			}
		}
		return true;
	}

	bool ReadBool(const UE::FUsdPrim& Prim, const FString& AttributeName, bool& OutValue)
	{
		UE::FUsdAttribute Attribute;
		UE::FVtValue Value;
		FString HeldType;
		if (!ReadHeldValue(Prim, AttributeName, Attribute, Value, HeldType))
		{
			return false;
		}

		if (HeldType == TEXT("bool"))
		{
			OutValue = Value.Get<bool>();
			return true;
		}

		WarnUnexpectedType(Attribute, HeldType, TEXT("bool"));
		return false;
	}

	bool ReadFloat(const UE::FUsdPrim& Prim, const FString& AttributeName, float& OutValue)
	{
		UE::FUsdAttribute Attribute;
		UE::FVtValue Value;
		FString HeldType;
		if (!ReadHeldValue(Prim, AttributeName, Attribute, Value, HeldType))
		{
			return false;
		}

		float ReadValue = 0.0f;
		if (HeldType == TEXT("float"))
		{
			ReadValue = Value.Get<float>();
		}
		else if (HeldType == TEXT("double"))
		{
			ReadValue = static_cast<float>(Value.Get<double>());
		}
		else if (HeldType.EndsWith(TEXT("half"), ESearchCase::CaseSensitive))
		{
			ReadValue = Value.Get<FFloat16>().GetFloat();
		}
		else
		{
			WarnUnexpectedType(Attribute, HeldType, TEXT("float"));
			return false;
		}

		if (!CheckFinite(Attribute, MakeArrayView(&ReadValue, 1)))
		{
			return false;
		}

		OutValue = ReadValue;
		return true;
	}

	bool ReadFloatArray(const UE::FUsdPrim& Prim, const FString& AttributeName, TArray<float>& OutValues)
	{
		UE::FUsdAttribute Attribute;
		UE::FVtValue Value;
		FString HeldType;
		if (!ReadHeldValue(Prim, AttributeName, Attribute, Value, HeldType))
		{
			return false;
		}

		TArray<float> ReadValues;
		if (IsArrayOf(Value, HeldType, TEXT("float")))
		{
			ReadValues = Value.Get<TArray<float>>();
		}
		else if (IsArrayOf(Value, HeldType, TEXT("double")))
		{
			const TArray<double> Values = Value.Get<TArray<double>>();
			ReadValues.Reserve(Values.Num());
			for (double Element : Values)
			{
				ReadValues.Add(static_cast<float>(Element));
			}
		}
		else
		{
			WarnUnexpectedType(Attribute, HeldType, TEXT("float[]"));
			return false;
		}

		if (!CheckFinite(Attribute, ReadValues))
		{
			return false;
		}

		OutValues = MoveTemp(ReadValues);
		return true;
	}

	bool ReadIntArray(const UE::FUsdPrim& Prim, const FString& AttributeName, TArray<int32>& OutValues)
	{
		UE::FUsdAttribute Attribute;
		UE::FVtValue Value;
		FString HeldType;
		if (!ReadHeldValue(Prim, AttributeName, Attribute, Value, HeldType))
		{
			return false;
		}

		if (IsArrayOf(Value, HeldType, TEXT("int")))
		{
			OutValues = Value.Get<TArray<int32>>();
			return true;
		}

		WarnUnexpectedType(Attribute, HeldType, TEXT("int[]"));
		return false;
	}

	/**
	 * Reads a token array as strings. FName comparisons ignore case, but this is editor-only code where FNames
	 * preserve case (WITH_CASE_PRESERVING_NAME), so the strings keep the authored case for case-sensitive matching.
	 */
	bool ReadTokenArray(const UE::FUsdPrim& Prim, const FString& AttributeName, TArray<FString>& OutValues)
	{
		UE::FUsdAttribute Attribute;
		UE::FVtValue Value;
		FString HeldType;
		if (!ReadHeldValue(Prim, AttributeName, Attribute, Value, HeldType))
		{
			return false;
		}

		if (IsArrayOf(Value, HeldType, TEXT("TfToken")))
		{
			const TArray<FName> Names = Value.Get<TArray<FName>>();
			OutValues.Reset(Names.Num());
			for (const FName& Name : Names)
			{
				// An empty token converts to NAME_None, whose string is "None"
				OutValues.Add(Name.IsNone() ? FString() : Name.ToString());
			}
			return true;
		}

		WarnUnexpectedType(Attribute, HeldType, TEXT("token[]"));
		return false;
	}

	/** Reads an optional override, leaving the existing value in place when the attribute has no authored opinion */
	void ReadOverride(const UE::FUsdPrim& Prim, const FString& AttributeName, bool& bOutOverride, float& OutValue)
	{
		UE::FUsdAttribute Attribute = Prim.GetAttribute(*AttributeName);
		if (Attribute && Attribute.HasAuthoredValue() && ReadFloat(Prim, AttributeName, OutValue))
		{
			bOutOverride = true;
		}
	}

	/** Returns the instance names of DynamicWindSimulationGroupAPI applied to the prim, in the order they were applied */
	TArray<FString> GetSimulationGroupInstanceNames(const UE::FUsdPrim& Prim)
	{
		const FString InstancePrefix = Tokens::SimulationGroupAPI + TEXT(":");

		TArray<FString> Result;
		for (const FName& AppliedSchema : Prim.GetAppliedSchemas())
		{
			const FString AppliedSchemaName = AppliedSchema.ToString();
			if (AppliedSchemaName.Len() > InstancePrefix.Len() && AppliedSchemaName.StartsWith(InstancePrefix, ESearchCase::CaseSensitive))
			{
				Result.Add(AppliedSchemaName.RightChop(InstancePrefix.Len()));
			}
		}

		return Result;
	}

	double GetStageMetersPerUnit(const UE::FUsdPrim& Prim)
	{
		// metersPerUnit has a schema fallback (centimeters), so this only fails for an invalid stage
		UE::FVtValue Value;
		if (Prim.GetStage().GetMetadata(TEXT("metersPerUnit"), Value))
		{
			const double MetersPerUnit = Value.Get<double>();
			if (MetersPerUnit > 0.0)
			{
				return MetersPerUnit;
			}
		}
		return 0.01;
	}

	FString MakeSimulationGroupAttributeName(const FString& InstanceName, const TCHAR* BaseName)
	{
		return FString::Printf(TEXT("%s:%s:%s"), *Tokens::SimulationGroupNamespace, *InstanceName, BaseName);
	}

	FDynamicWindSimulationGroupData ReadSimulationGroup(const UE::FUsdPrim& Prim, const FString& InstanceName)
	{
		auto AttributeName = [&InstanceName](const TCHAR* BaseName)
		{
			return MakeSimulationGroupAttributeName(InstanceName, BaseName);
		};

		// Defaults match the schema's fallbacks, for when the schema isn't registered or the instance isn't applied
		FDynamicWindSimulationGroupData Group;
		Group.Influence = 1.0f;
		Group.MinInfluence = 1.0f;
		Group.MaxInfluence = 1.0f;
		ReadBool(Prim, AttributeName(TEXT("useDualInfluence")), Group.bUseDualInfluence);
		ReadFloat(Prim, AttributeName(TEXT("influence")), Group.Influence);
		ReadFloat(Prim, AttributeName(TEXT("minInfluence")), Group.MinInfluence);
		ReadFloat(Prim, AttributeName(TEXT("maxInfluence")), Group.MaxInfluence);
		ReadFloat(Prim, AttributeName(TEXT("shiftTop")), Group.ShiftTop);
		ReadBool(Prim, AttributeName(TEXT("isTrunk")), Group.bIsTrunkGroup);

		ReadOverride(Prim, AttributeName(TEXT("baseFrequencyScale")), Group.bOverrideBaseFrequencyScale, Group.BaseFrequencyScale);
		ReadOverride(Prim, AttributeName(TEXT("tipFrequencyScale")), Group.bOverrideTipFrequencyScale, Group.TipFrequencyScale);
		ReadOverride(Prim, AttributeName(TEXT("modalFrequencyScale")), Group.bOverrideModalFrequencyScale, Group.ModalFrequencyScale);
		ReadOverride(Prim, AttributeName(TEXT("flutterFrequencyScale")), Group.bOverrideFlutterFrequencyScale, Group.FlutterFrequencyScale);
		ReadOverride(Prim, AttributeName(TEXT("tipFalloffPower")), Group.bOverrideTipFalloffPower, Group.TipFalloffPower);
		ReadOverride(Prim, AttributeName(TEXT("baseSettlingTimeScale")), Group.bOverrideBaseSettlingTimeScale, Group.BaseSettlingTimeScale);
		ReadOverride(Prim, AttributeName(TEXT("tipSettlingTimeScale")), Group.bOverrideTipSettlingTimeScale, Group.TipSettlingTimeScale);
		ReadOverride(Prim, AttributeName(TEXT("baseMaxBendAngle")), Group.bOverrideBaseMaxBendAngle, Group.BaseMaxBendAngle);
		ReadOverride(Prim, AttributeName(TEXT("tipMaxBendAngle")), Group.bOverrideTipMaxBendAngle, Group.TipMaxBendAngle);
		ReadOverride(Prim, AttributeName(TEXT("lengthFrequencyVariation")), Group.bOverrideLengthFrequencyVariation, Group.LengthFrequencyVariation);
		ReadOverride(Prim, AttributeName(TEXT("stiffnessCompensationScale")), Group.bOverrideStiffnessCompensationScale, Group.StiffnessCompensationScale);

		ReadFloat(Prim, AttributeName(TEXT("windResponseScale")), Group.WindResponseScale);

		return Group;
	}

	/** Reads DynamicWindSkeletonAPI_1 and its DynamicWindSimulationGroupAPI instances */
	FDynamicWindSkeletalImportData ReadImportData_1(const UE::FUsdPrim& Prim)
	{
		const FText PrimPathText = FText::FromString(Prim.GetPrimPath().GetString());

		FDynamicWindSkeletalImportData ImportData;
		ReadBool(Prim, Tokens::IsGroundCover, ImportData.bIsGroundCover);
		ReadFloat(Prim, Tokens::GustAttenuation, ImportData.GustAttenuation);

		TArray<FString> GroupNames = GetSimulationGroupInstanceNames(Prim);
		for (const FString& GroupName : GroupNames)
		{
			ImportData.SimulationGroups.Add(ReadSimulationGroup(Prim, GroupName));
		}

		TArray<FString> JointNames;
		TArray<FString> JointGroupNames;
		ReadTokenArray(Prim, Tokens::JointNames, JointNames);
		ReadTokenArray(Prim, Tokens::JointSimulationGroupNames, JointGroupNames);
		if (JointGroupNames.Num() != JointNames.Num())
		{
			USD_LOG_USERWARNING(FText::Format(
				LOCTEXT("JointGroupCountMismatch", "'{0}' has {1} joint names but {2} joint simulation group names. Joints without a group name will be assigned to the first simulation group."),
				PrimPathText,
				JointNames.Num(),
				JointGroupNames.Num()
			));
		}

		int32 NumEmptyGroupNames = 0;
		ImportData.Joints.Reserve(JointNames.Num());
		for (int32 JointIndex = 0; JointIndex < JointNames.Num(); ++JointIndex)
		{
			int32 GroupIndex = 0;
			if (JointGroupNames.IsValidIndex(JointIndex))
			{
				const FString& JointGroupName = JointGroupNames[JointIndex];
				if (JointGroupName.IsEmpty())
				{
					++NumEmptyGroupNames;
				}
				else
				{
					GroupIndex = GroupNames.IndexOfByPredicate(
						[&JointGroupName](const FString& GroupName)
						{
							return GroupName.Equals(JointGroupName, ESearchCase::CaseSensitive);
						}
					);

					if (GroupIndex == INDEX_NONE)
					{
						// Referenced but never applied: unless it authored attributes anyway, this yields the same
						// defaults as an applied instance with nothing authored
						GroupIndex = GroupNames.Add(JointGroupName);
						ImportData.SimulationGroups.Add(ReadSimulationGroup(Prim, JointGroupName));
					}
				}
			}

			FDynamicWindJointImportData& Joint = ImportData.Joints.AddDefaulted_GetRef();
			Joint.JointName = FName(*JointNames[JointIndex]);
			Joint.SimulationGroupIndex = GroupIndex;
		}

		if (NumEmptyGroupNames > 0)
		{
			USD_LOG_USERWARNING(FText::Format(
				LOCTEXT("EmptyJointGroupNames", "'{0}' has {1} joints with an empty simulation group name. They will be assigned to the first simulation group."),
				PrimPathText,
				NumEmptyGroupNames
			));
		}

		// Joint structure is optional and all-or-nothing: partial data is more likely to be misaligned than useful
		TArray<float> SegmentLengths;
		TArray<int32> SampleCounts;
		TArray<float> RadiusSamples;
		TArray<float> SampleDistances;
		ReadFloatArray(Prim, Tokens::JointSegmentLengths, SegmentLengths);
		ReadIntArray(Prim, Tokens::JointSampleCounts, SampleCounts);
		ReadFloatArray(Prim, Tokens::JointRadiusSamples, RadiusSamples);
		ReadFloatArray(Prim, Tokens::JointSampleDistances, SampleDistances);

		const bool bHasAnyStructure = !SegmentLengths.IsEmpty() || !SampleCounts.IsEmpty() || !RadiusSamples.IsEmpty() || !SampleDistances.IsEmpty();
		if (bHasAnyStructure)
		{
			// Summed in 64 bits so that hostile counts can't wrap around into a total that matches the sample arrays
			int64 TotalSampleCount = 0;
			bool bHasNegativeCount = false;
			for (int32 SampleCount : SampleCounts)
			{
				bHasNegativeCount |= SampleCount < 0;
				TotalSampleCount += SampleCount;
			}

			const bool bIsStructureValid = !bHasNegativeCount
				&& (SegmentLengths.IsEmpty() || SegmentLengths.Num() == JointNames.Num())
				&& (SampleCounts.IsEmpty() || SampleCounts.Num() == JointNames.Num())
				&& RadiusSamples.Num() == TotalSampleCount
				&& SampleDistances.Num() == TotalSampleCount;

			if (bIsStructureValid)
			{
				// Joint structure is authored in stage units, but stored in meters
				const float MetersPerUnit = static_cast<float>(GetStageMetersPerUnit(Prim));

				int32 SampleOffset = 0;
				for (int32 JointIndex = 0; JointIndex < ImportData.Joints.Num(); ++JointIndex)
				{
					FDynamicWindJointImportData& Joint = ImportData.Joints[JointIndex];
					if (SegmentLengths.IsValidIndex(JointIndex))
					{
						Joint.AuthoredSegmentLengthM = SegmentLengths[JointIndex] * MetersPerUnit;
					}

					const int32 SampleCount = SampleCounts.IsValidIndex(JointIndex) ? SampleCounts[JointIndex] : 0;
					Joint.AuthoredRadiusSamplesM.Reserve(SampleCount);
					Joint.AuthoredSampleDistancesM.Reserve(SampleCount);
					for (int32 SampleIndex = SampleOffset; SampleIndex < SampleOffset + SampleCount; ++SampleIndex)
					{
						Joint.AuthoredRadiusSamplesM.Add(RadiusSamples[SampleIndex] * MetersPerUnit);
						Joint.AuthoredSampleDistancesM.Add(SampleDistances[SampleIndex] * MetersPerUnit);
					}
					SampleOffset += SampleCount;
				}
			}
			else
			{
				USD_LOG_USERWARNING(FText::Format(
					LOCTEXT("InvalidJointStructure", "'{0}' has joint structure data that doesn't match its {1} joints (negative sample counts, or array sizes that don't match the joints or the sample count total). The joint structure will be ignored and estimated from the mesh instead."),
					PrimPathText,
					JointNames.Num()
				));
			}
		}

		return ImportData;
	}

	/** Reads the original, unversioned DynamicWindSkeletonAPI */
	FDynamicWindSkeletalImportData ReadImportData_0(const UE::FUsdPrim& Prim)
	{
		FDynamicWindSkeletalImportData ImportData;
		ReadBool(Prim, Tokens::IsGroundCover, ImportData.bIsGroundCover);
		ReadFloat(Prim, Tokens::GustAttenuation, ImportData.GustAttenuation);

		TArray<FString> JointNames;
		TArray<int32> SimulationGroups;
		TArray<float> SimulationGroupInfluences;
		TArray<int32> SimulationGroupNumInfluences;
		TArray<float> SimulationGroupShiftTops;
		TArray<int32> TrunkSimulationGroups;
		ReadTokenArray(Prim, Tokens::JointNames, JointNames);
		ReadIntArray(Prim, Tokens::JointSimulationGroups, SimulationGroups);
		ReadFloatArray(Prim, Tokens::SimulationGroupInfluences, SimulationGroupInfluences);
		ReadIntArray(Prim, Tokens::SimulationGroupNumInfluences, SimulationGroupNumInfluences);
		ReadFloatArray(Prim, Tokens::SimulationGroupShiftTops, SimulationGroupShiftTops);
		ReadIntArray(Prim, Tokens::TrunkSimulationGroups, TrunkSimulationGroups);

		auto SafeGetValue = []<typename ValueType>(const TArray<ValueType>& Array, int32 Index, ValueType Default)
		{
			return Array.IsValidIndex(Index) ? Array[Index] : Default;
		};

		for (int32 JointNameIndex = 0; JointNameIndex < JointNames.Num(); ++JointNameIndex)
		{
			ImportData.Joints.Add(
				{
					.JointName = FName(*JointNames[JointNameIndex]),
					.SimulationGroupIndex = SafeGetValue(SimulationGroups, JointNameIndex, 0)
				}
			);
		}

		if (SimulationGroupNumInfluences.IsEmpty())
		{
			// all single influence simulation groups
			const int32 NumGroups = SimulationGroupInfluences.Num();
			ImportData.SimulationGroups.AddDefaulted(NumGroups);
			for (int32 GroupIndex = 0; GroupIndex < NumGroups; ++GroupIndex)
			{
				FDynamicWindSimulationGroupData& Group = ImportData.SimulationGroups[GroupIndex];
				Group.Influence = SafeGetValue(SimulationGroupInfluences, GroupIndex, 1.0f);
				Group.ShiftTop = SafeGetValue(SimulationGroupShiftTops, GroupIndex, 0.0f);
			}
		}
		else
		{
			const int32 NumGroups = SimulationGroupNumInfluences.Num();
			ImportData.SimulationGroups.AddDefaulted(NumGroups);
			int32 InfluenceIndex = 0;
			for (int32 GroupIndex = 0; GroupIndex < NumGroups; ++GroupIndex)
			{
				FDynamicWindSimulationGroupData& Group = ImportData.SimulationGroups[GroupIndex];
				Group.ShiftTop = SafeGetValue(SimulationGroupShiftTops, GroupIndex, 0.0f);

				const int32 NumInfluences = SimulationGroupNumInfluences[GroupIndex];
				if (NumInfluences == 2)
				{
					// dual influence group
					Group.bUseDualInfluence = true;
					Group.MinInfluence = SafeGetValue(SimulationGroupInfluences, InfluenceIndex, 1.0f);
					Group.MaxInfluence = SafeGetValue(SimulationGroupInfluences, InfluenceIndex + 1, 1.0f);
					InfluenceIndex += 2;
				}
				else
				{
					// single influence group
					Group.Influence = SafeGetValue(SimulationGroupInfluences, InfluenceIndex, 1.0f);
					InfluenceIndex++;
				}
			}
		}

		// mark trunk groups
		for (int32 TrunkSimulationGroup : TrunkSimulationGroups)
		{
			if (ImportData.SimulationGroups.IsValidIndex(TrunkSimulationGroup))
			{
				ImportData.SimulationGroups[TrunkSimulationGroup].bIsTrunkGroup = true;
			}
		}

		return ImportData;
	}
}

/**
 * Hooks USD translation of Skeleton prims to gather DynamicWind data from any supported version of DynamicWindSkeletonAPI.
 *
 * Writes to the Skeleton prim's main scene node rather than to nodes produced by the built-in Skeleton handler, so it
 * doesn't depend on where it lands in the registered (or user customized) handler order.
 */
class FSkeletonSchemaHandler : public UE::Interchange::USD::FSchemaHandler
{
public:
	virtual const FString& GetHandlerName() const override
	{
		static const FString HandlerName = TEXT("DynamicWindSkeleton");
		return HandlerName;
	}

	virtual const FString& GetTargetSchemaName() const override
	{
		static const FString TargetSchemaName = TEXT("Skeleton");
		return TargetSchemaName;
	}

	// Every Skeleton prim is handled, with or without DynamicWind data, so the pipeline can tell a skeleton whose wind
	// data was removed from the source apart from one this handler never ran on

	virtual bool OnTranslate(
		const UE::FUsdPrim& Prim,
		UE::Interchange::USD::FTraversalInfo& TraversalInfo,
		UE::Interchange::USD::FHandlerAccumulatedInfo& AccumulatedInfo,
		UInterchangeUsdContext& UsdContext) override;
};

bool FSkeletonSchemaHandler::OnTranslate(
	const UE::FUsdPrim& Prim,
	UE::Interchange::USD::FTraversalInfo& TraversalInfo,
	UE::Interchange::USD::FHandlerAccumulatedInfo& AccumulatedInfo,
	UInterchangeUsdContext& UsdContext)
{
	const bool bHasSkeletonAPI_1 = Prim.HasAPI(*Tokens::SkeletonAPI_1);
	const bool bHasSkeletonAPI_0 = Prim.HasAPI(*Tokens::SkeletonAPI_0);

	UInterchangeBaseNode* SkeletonSceneNode = AccumulatedInfo.GetOrCreateMainSceneNode(Prim, TraversalInfo, UsdContext);
	if (SkeletonSceneNode == nullptr)
	{
		// Happens when the caller disabled scene node generation for this prim (e.g. collapsed subtrees)
		if (bHasSkeletonAPI_1 || bHasSkeletonAPI_0)
		{
			USD_LOG_USERWARNING(FText::Format(
				LOCTEXT("NoSceneNodeForSkeleton", "'{0}' has DynamicWind data, but was translated without a scene node (e.g. as part of a collapsed subtree), so its DynamicWind data won't be imported."),
				FText::FromString(Prim.GetPrimPath().GetString())
			));
		}
		return false;
	}

	const TOptional<FString> PayloadKey;
	using AttrAPI = UInterchangeUserDefinedAttributesAPI;
	AttrAPI::CreateUserDefinedAttribute(SkeletonSceneNode, Tokens::SkeletonPrimPath, Prim.GetPrimPath().GetString(), PayloadKey);

	if (!bHasSkeletonAPI_1 && !bHasSkeletonAPI_0)
	{
		return true;
	}

	FDynamicWindSkeletalImportData ImportData;
	if (bHasSkeletonAPI_1)
	{
		if (bHasSkeletonAPI_0)
		{
			USD_LOG_USERWARNING(FText::Format(
				LOCTEXT("MultipleSkeletonAPIVersions", "'{0}' has both {1} and {2} applied. Only {2} will be imported."),
				FText::FromString(Prim.GetPrimPath().GetString()),
				FText::FromString(Tokens::SkeletonAPI_0),
				FText::FromString(Tokens::SkeletonAPI_1)
			));
		}
		ImportData = Internal::ReadImportData_1(Prim);
	}
	else
	{
		ImportData = Internal::ReadImportData_0(Prim);
	}

	FString ImportDataJson;
	if (!FJsonObjectConverter::UStructToJsonObjectString(ImportData, ImportDataJson))
	{
		return false;
	}

	AttrAPI::CreateUserDefinedAttribute(SkeletonSceneNode, Tokens::ImportDataJson, ImportDataJson, PayloadKey);

	return true;
}

/** Returns the translated scene node that FSkeletonSchemaHandler stamped for the skeleton rooted at RootJointUid, if any */
static const UInterchangeSceneNode* FindDynamicWindSkeletonSceneNode(const UInterchangeBaseNodeContainer& BaseNodeContainer, const FString& RootJointUid)
{
	const FString SkeletonPrimPath = UE::Interchange::USD::GetSkeletonPrimPathFromNodeUid(RootJointUid);
	if (SkeletonPrimPath.IsEmpty())
	{
		return nullptr;
	}

	const UInterchangeSceneNode* FoundNode = nullptr;
	BaseNodeContainer.BreakableIterateNodesOfType<UInterchangeSceneNode>(
		[&SkeletonPrimPath, &FoundNode](const FString& NodeUid, UInterchangeSceneNode* SceneNode)
		{
			FString StampedPrimPath;
			TOptional<FString> PayloadKey;
			if (UInterchangeUserDefinedAttributesAPI::GetUserDefinedAttribute(SceneNode, Tokens::SkeletonPrimPath, StampedPrimPath, PayloadKey)
				&& StampedPrimPath.Equals(SkeletonPrimPath, ESearchCase::CaseSensitive))
			{
				FoundNode = SceneNode;
				return true;
			}
			return false;
		}
	);

	return FoundNode;
}

#endif // USE_USD_SDK

void InitializeUSDImport()
{
#if USE_USD_SDK
	using namespace UE::Interchange::USD;
	using namespace DynamicWind::USD::Internal;

	// The built-in handlers are registered on module startup. Ours no longer depends on running after them, but the
	// registry and translator types need to be live before we touch them.
	FModuleManager::Get().LoadModuleChecked(TEXT("InterchangeOpenUSDImport"));

	const FString UsdPluginsDir =
		FPaths::ConvertRelativePathToFull(
			FPaths::Combine(
				IPluginManager::Get().FindPlugin(TEXT("DynamicWind"))->GetBaseDir(),
				TEXT("Resources"),
				TEXT("UsdResources"),
				TEXT("Plugins")));

	UnrealUSDWrapper::RegisterPlugins(UsdPluginsDir);

	SkeletonSchemaHandlerName = FSchemaHandlerRegistry::Register<DynamicWind::USD::FSkeletonSchemaHandler>();

	// On post-engine init, ensure we have our pipeline added to the list for Interchange USD in the default stack
	auto RegisterPipelines = []()
	{
		UInterchangeProjectSettings* ProjectSettings = GetMutableDefault<UInterchangeProjectSettings>();
		if (!ProjectSettings)
		{
			return;
		}

		FInterchangeContentImportSettings& AssetImportSettings = ProjectSettings->ContentImportSettings;
		const FName DefaultPipelineStack = AssetImportSettings.DefaultPipelineStack;
		if (FInterchangePipelineStack* PipelineStack = AssetImportSettings.PipelineStacks.Find(DefaultPipelineStack))
		{
			FInterchangeTranslatorPipelines* USDTranslatorPipelines = PipelineStack->PerTranslatorPipelines.FindByPredicate(
				[](const FInterchangeTranslatorPipelines& TranslatorPipelines)
				{
					if (UClass* TranslatorClass = TranslatorPipelines.Translator.Get())
					{
						return TranslatorClass->IsChildOf(UInterchangeUSDTranslator::StaticClass());
					}
					return false;
				}
			);

			if (USDTranslatorPipelines)
			{
				static const FSoftObjectPath DynamicWindPipelinePath(TEXT("/DynamicWind/Pipelines/DynamicWindInterchangePipeline.DynamicWindInterchangePipeline"));
				USDTranslatorPipelines->Pipelines.AddUnique(DynamicWindPipelinePath);
			}
			else
			{
				UE_LOGF(LogDynamicWind, Warning,
					"Cannot find translator pipelines for OpenUSD in Interchange's default asset pipeline stack, %ls. DynamicWind asset user data may not import correctly.",
					*DefaultPipelineStack.ToString());
			}
		}
		else
		{
			UE_LOGF(LogDynamicWind, Warning, "Cannot find Interchange's default asset pipeline stack to add pipelines. DynamicWind asset user data may not import properly.");
		}
	};

	OnPostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddLambda(RegisterPipelines);
#endif // USE_USD_SDK
}

void ShutdownUSDImport()
{
#if USE_USD_SDK
	using namespace UE::Interchange::USD;
	using namespace DynamicWind::USD::Internal;

	if (!SkeletonSchemaHandlerName.IsEmpty())
	{
		FSchemaHandlerRegistry::Unregister(SkeletonSchemaHandlerName);
		SkeletonSchemaHandlerName.Reset();
	}

	if (OnPostEngineInitHandle.IsValid())
	{
		FCoreDelegates::GetOnPostEngineInit().Remove(OnPostEngineInitHandle);
		OnPostEngineInitHandle.Reset();
	}
#endif // USE_USD_SDK
}

} // namespace DynamicWind::USD

void UDynamicWindSkeletalMeshInterchangePipeline::ExecutePostImportPipeline(
	const UInterchangeBaseNodeContainer* BaseNodeContainer,
	const FString& NodeKey,
	UObject* CreatedAsset,
	bool bIsAReimport)
{
#if USE_USD_SDK
	using namespace DynamicWind::USD;

	USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(CreatedAsset);
	if (SkeletalMesh == nullptr || BaseNodeContainer == nullptr)
	{
		return;
	}

	const UInterchangeSkeletalMeshFactoryNode* SkeletalMeshNode = Cast<UInterchangeSkeletalMeshFactoryNode>(BaseNodeContainer->GetNode(NodeKey));
	if (SkeletalMeshNode == nullptr)
	{
		return;
	}

	// Now we need the skeleton factory node to retrieve the imported data. Assume LOD 0 - we don't support per-LOD wind.

	TArray<FString> LodDataUniqueIds;
	SkeletalMeshNode->GetLodDataUniqueIds(LodDataUniqueIds);

	if (LodDataUniqueIds.Num() == 0)
	{
		return;
	}

	const UInterchangeSkeletalMeshLodDataNode* LodDataNode = Cast<UInterchangeSkeletalMeshLodDataNode>(BaseNodeContainer->GetNode(LodDataUniqueIds[0]));
	if (LodDataNode == nullptr)
	{
		return;
	}

	FString SkeletonNodeUid;
	if (!LodDataNode->GetCustomSkeletonUid(SkeletonNodeUid))
	{
		return;
	}

	const UInterchangeSkeletonFactoryNode* SkeletonNode = Cast<UInterchangeSkeletonFactoryNode>(BaseNodeContainer->GetNode(SkeletonNodeUid));
	if (SkeletonNode == nullptr)
	{
		return;
	}

	FString RootJointUid;
	if (!SkeletonNode->GetCustomRootJointUid(RootJointUid))
	{
		return;
	}

	// No stamped node means the schema handler didn't translate this skeleton (it isn't registered, it was excluded from
	// a custom handler order, or scene node generation was disabled), so we know nothing about its DynamicWind data and
	// must leave any existing data alone
	const UInterchangeSceneNode* WindDataNode = FindDynamicWindSkeletonSceneNode(*BaseNodeContainer, RootJointUid);
	if (WindDataNode == nullptr)
	{
		return;
	}

	UDynamicWindSkeletalData* ExistingData = SkeletalMesh->GetAssetUserData<UDynamicWindSkeletalData>();

	FString ImportDataJson;
	TOptional<FString> PayloadKey;
	if (!UInterchangeUserDefinedAttributesAPI::GetUserDefinedAttribute(WindDataNode, Tokens::ImportDataJson, ImportDataJson, PayloadKey))
	{
		// The source has no DynamicWind data. Only remove data that a previous USD import created, so data applied
		// some other way (e.g. from a JSON file) survives reimporting a USD file that never had any.
		if (ExistingData != nullptr && ExistingData->GetPackage()->GetMetaData().HasValue(ExistingData, Tokens::ImportedFromUSDMetaData))
		{
			SkeletalMesh->RemoveUserDataOfClass(UDynamicWindSkeletalData::StaticClass());
		}
		return;
	}

	FDynamicWindSkeletalImportData ImportData;
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(ImportDataJson, &ImportData))
	{
		UE_LOGF(LogDynamicWind, Error, "Failed to read the DynamicWind data translated from USD for SkeletalMesh %ls.", *SkeletalMesh->GetFullName());
		return;
	}

	if (UDynamicWindSkeletalData* WindData = DynamicWind::ImportSkeletalData(*SkeletalMesh, ImportData))
	{
		WindData->GetPackage()->GetMetaData().SetValue(WindData, Tokens::ImportedFromUSDMetaData, TEXT("True"));
	}
#endif // USE_USD_SDK
}

#undef LOCTEXT_NAMESPACE
