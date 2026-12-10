// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosVisualDebugger/ChaosVDMemWriterReader.h"

namespace Chaos::VisualDebugger
{
	FStringView FChaosVDArchiveHeader::WrapperTypeName = TEXT("FChaosVDArchiveHeader");

	bool FChaosVDArchiveHeader::Serialize(FArchive& Ar)
	{
		Ar << EngineVersion;

		uint8 CustomVersionFormat = static_cast<uint8>(ECustomVersionSerializationFormat::Latest);
		Ar << CustomVersionFormat;
		CustomVersionContainer.Serialize(Ar, static_cast<ECustomVersionSerializationFormat>(CustomVersionFormat));

		return !Ar.IsError();
	}

	FChaosVDArchiveHeader FChaosVDArchiveHeader::Current()
	{
		FChaosVDArchiveHeader CurrentVersion;

		CurrentVersion.EngineVersion = FEngineVersion::Current();
		CurrentVersion.CustomVersionContainer = FCurrentCustomVersions::GetAll();

		return CurrentVersion;
	}
}
