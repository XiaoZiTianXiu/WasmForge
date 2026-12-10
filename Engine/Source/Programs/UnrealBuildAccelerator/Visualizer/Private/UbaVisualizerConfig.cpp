// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaVisualizerConfig.h"
#include "UbaConfig.h"
#include "UbaPlatform.h"

namespace uba
{
	VisualizerConfig::VisualizerConfig(const tchar* fn) : filename(fn)
	{
		#if PLATFORM_WINDOWS
		fontName = TC("Segoe UI");
		#else
		fontName = TC("HelveticaNeue");
		#endif
	}

	bool VisualizerConfig::Load(Logger& logger)
	{
		Config config;
		if (!config.LoadFromFile(logger, filename.c_str()))
		{
			#if PLATFORM_WINDOWS
			DWORD value = 1;
			DWORD valueSize = sizeof(value);
			if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &value, &valueSize) == ERROR_SUCCESS)
				DarkMode = value == 0;
			#endif
			return false;
		}
		config.GetValueAsInt(x, TC("X"));
		config.GetValueAsInt(y, TC("Y"));
		config.GetValueAsU32(width, TC("Width"));
		config.GetValueAsU32(height, TC("Height"));
		config.GetValueAsBool(placementInPixels, TC("PlacementInPixels"));
		config.GetValueAsBool(maximized, TC("Maximized"));
		config.GetValueAsU32(fontSize, TC("FontSize"));
		config.GetValueAsU32(tooltipFontSize, TC("TooltipFontSize"));
		config.GetValueAsU32(menuFontSize, TC("MenuFontSize"));
		config.GetValueAsString(fontName, TC("FontName"));
		config.GetValueAsU32(maxActiveVisible, TC("MaxActiveVisible"));
		config.GetValueAsU32(maxActiveProcessHeight, TC("MaxActiveProcessHeight"));

		config.GetValueAsU32(boxHeight, TC("BoxHeight"));
		config.GetValueAsU32(graphHeight, TC("GraphHeight"));
		u64 temp;
		if (config.GetValueAsU64(temp, TC("HorizontalScrollValue")))
			horizontalScaleValue = float(double(temp) / 10000000.0);

#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) config.GetValueAsBool(show##name, TC("Show" #name));
		UBA_VISUALIZER_FLAGS1
		#undef UBA_VISUALIZER_FLAG
		#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) config.GetValueAsBool(name, TC(#name));
		UBA_VISUALIZER_FLAGS2
		#undef UBA_VISUALIZER_FLAG

		config.GetValueAsBool(useGDI, TC("UseGDI"));
		hasActiveWorkViewSetting = config.GetValueAsBool(ActiveWorkView, TC("ActiveWorkView"));
		config.GetValueAsBool(AnimateActiveWork, TC("AnimateActiveWork"));
		config.GetValueAsBool(FilterCompactView, TC("FilterCompactView"));
		config.GetValueAsBool(ProcessTooltipDetailsExpanded, TC("ProcessTooltipDetailsExpanded"));
		if (!hasActiveWorkViewSetting && showActiveProcesses && !showTitleBars && !showDetailedData && !showCpuMemStats && !showNetworkStats && !showDriveStats && !showProcessBars)
		{
			// Migrate the old checkbox preset once; future switches leave all layers alone.
			ActiveWorkView = true;
			showTitleBars = showProcessBars = showFinishedProcesses = true;
			showCpuMemStats = showNetworkStats = showDriveStats = true;
			showActiveProcesses = false;
		}

		fontSize = Max(8u, Min(fontSize, 30u));
		tooltipFontSize = Max(9u, Min(tooltipFontSize, 20u));
		menuFontSize = Max(9u, Min(menuFontSize, 20u));
		boxHeight = Max(1u, Min(boxHeight, 64u));
		graphHeight = Max(24u, Min(graphHeight, 192u));
		maxActiveProcessHeight = Max(5u, Min(maxActiveProcessHeight, 32u));
		maxActiveVisible = Min(maxActiveVisible, 1000u);
		horizontalScaleValue = Max(horizontalScaleValue, 0.001f);
		return true;
	}

	bool VisualizerConfig::Save(Logger& logger)
	{
		Config config;
		config.AddValue(TC("X"), x);
		config.AddValue(TC("Y"), y);
		config.AddValue(TC("Width"), width);
		config.AddValue(TC("Height"), height);
		config.AddValue(TC("PlacementInPixels"), placementInPixels);
		config.AddValue(TC("Maximized"), maximized);
		config.AddValue(TC("FontSize"), fontSize);
		config.AddValue(TC("TooltipFontSize"), tooltipFontSize);
		config.AddValue(TC("MenuFontSize"), menuFontSize);
		config.AddValue(TC("FontName"), fontName.c_str());
		config.AddValue(TC("MaxActiveVisible"), maxActiveVisible);
		config.AddValue(TC("MaxActiveProcessHeight"), maxActiveProcessHeight);

		config.AddValue(TC("BoxHeight"), boxHeight);
		config.AddValue(TC("GraphHeight"), graphHeight);
		config.AddValue(TC("HorizontalScrollValue"), u64(double(horizontalScaleValue)*10000000.0));

		#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) config.AddValue(TC("Show" #name), show##name);
		UBA_VISUALIZER_FLAGS1
		#undef UBA_VISUALIZER_FLAG
		#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) config.AddValue(TC(#name), name);
		UBA_VISUALIZER_FLAGS2
		#undef UBA_VISUALIZER_FLAG

		config.AddValue(TC("UseGDI"), useGDI);
		config.AddValue(TC("ActiveWorkView"), ActiveWorkView);
		config.AddValue(TC("AnimateActiveWork"), AnimateActiveWork);
		config.AddValue(TC("FilterCompactView"), FilterCompactView);
		config.AddValue(TC("ProcessTooltipDetailsExpanded"), ProcessTooltipDetailsExpanded);

		return config.SaveToFile(logger, filename.c_str());
	}
}
