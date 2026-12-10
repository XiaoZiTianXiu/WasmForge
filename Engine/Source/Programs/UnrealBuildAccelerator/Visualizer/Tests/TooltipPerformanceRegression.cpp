// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define UBA_TOOLTIP_SELECTION_TEST_ENTRY FixtureSelectionMain
#include "TooltipSelectionRegression.cpp"
#include <chrono>

struct PerformanceContext : SelectionContext
{
	u64 measuredCharacters = 0;
	u32 draws = 0;
	SIZE GetTextSize(StringView text) override { measuredCharacters += text.count; return SelectionContext::GetTextSize(text); }
	void Text(int, int, StringView, const RECT*) override { ++draws; }
};

int wmain()
{
	TestLogger logger; SelectionBackend backend; VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	PerformanceContext context;
	v.m_clientWidth = context.size.cx; v.m_clientHeight = context.size.cy;
	v.UpdateDefaultFont(); v.UpdateProcessFont(); v.m_selectionPinned = true;
	for (u32 scenario : {0u, 1u, 2u})
	{
		bool longLine = scenario != 0;
		TooltipReport report; report.diagnosticLayout = true; report.interactive = true;
		TString text; text.resize(longLine ? 100000 : 200);
		for (size_t i = 0; i < text.size(); ++i) text[i] = tchar('a' + i % 26);
		for (u32 i = 0; i < (longLine ? 1u : 500u); ++i)
		{
			auto& group = report.errorGroups.emplace_back(); group.firstRow = u32(report.rows.size());
			report.Add(TooltipReport::Section, TCV("Compile error"));
			for (u32 j = 0; j < (longLine ? 1u : 10u); ++j) report.Add(j % 2 || scenario == 2 ? TooltipReport::SourceLink : TooltipReport::Text, text);
			group.endRow = u32(report.rows.size());
		}
		context.measuredCharacters = 0;
		auto start = std::chrono::steady_clock::now();
		v.PaintTooltipReport(context, report);
		auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		printf("%s cold layout: %.3f ms, %llu measured characters\n", scenario == 2 ? "100k-character link" : longLine ? "100k-character line" : "500 errors / 5500 rows", elapsed, context.measuredCharacters);
		auto measured = context.measuredCharacters;
		u32 maxDraws = 0;
		start = std::chrono::steady_clock::now();
		for (int frame = 0; frame < 200; ++frame)
		{
			v.m_tooltipScroll = int(u64(v.m_tooltipScrollMax) * frame / 199);
			context.draws = 0;
			v.PaintTooltipReport(context, report);
			maxDraws = Max(maxDraws, context.draws);
			Check(!v.m_tooltipTextRuns.empty(), "scrolling retains visible selection runs");
			for (auto& run : v.m_tooltipTextRuns)
				Check(run.text.Equals(StringView(report.copyText.data() + run.offset, run.text.count)), "visible selection offsets retain original text while scrolling");
		}
		elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		printf("Warm scroll: %.3f ms / 200 frames, maximum %u text draws per frame\n", elapsed, maxDraws);
		Check(measured == context.measuredCharacters, "scrolling never remeasures the report");
		// Assert bounded work instead of machine-dependent timing thresholds.
		Check(maxDraws <= u32(context.size.cy / v.m_tooltipFont.height + 4), "paint submits only viewport-sized text, even within one huge wrapped row");
		Check(measured < report.copyText.size() * 30, "wrapping never measures large remaining suffixes for each visible line");
		v.ClearTooltipInteraction();
	}
	puts("Tooltip performance regression passed");
	return 0;
}
