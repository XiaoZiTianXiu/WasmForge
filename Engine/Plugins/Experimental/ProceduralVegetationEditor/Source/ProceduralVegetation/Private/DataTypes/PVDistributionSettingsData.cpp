// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataTypes/PVDistributionSettingsData.h"
#include "PCGContext.h"
#include "Data/PCGPointData.h"

PCG_DEFINE_TYPE_INFO(FPVDataTypeInfoDistributionParametricSettings,   UPVDistributionParametricSettingsData);
PCG_DEFINE_TYPE_INFO(FPVDataTypeInfoDistributionHormoneBasedSettings, UPVDistributionHormoneBasedSettingsData);
PCG_DEFINE_TYPE_INFO(FPVDataTypeInfoDistributionVectorSettings,       UPVDistributionVectorSettingsData);
PCG_DEFINE_TYPE_INFO(FPVDataTypeInfoDistributionConditionSettings,           UPVDistributionConditionSettingsData);
