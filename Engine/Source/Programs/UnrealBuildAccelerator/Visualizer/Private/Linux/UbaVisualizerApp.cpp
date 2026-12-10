// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTraceChannel.h"
#include "UbaTraceReader.h"

#include "UbaVisualizerLinux.h"
#include "UbaVisualizerLiveTest.h"
#include "UbaVisualizerLinuxApi.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>

int main(int argc, char* argv[])
{
	if (argc == 3 && !std::strcmp(argv[1], "-live-test-producer"))
		return uba::RunLinuxTraceProducer(argv[2]);
	uba::VisualizerLinuxOptions options;
	bool checkRuntime = false;
	for (int i = 1; i < argc; ++i)
	{
		const char* arg = argv[i];
		if (!std::strcmp(arg,"-help") || !std::strcmp(arg,"--help"))
		{
			std::puts("UbaVisualizer (native Linux / Wayland or X11 / OpenGL)\n"
				"  -file=/path/trace.uba       Open a recorded trace\n"
				"  -named=name                 Open a named live trace\n"
				"  -listen[=channel]           Follow live traces (default: Default)\n"
				"  -replay=N                   Replay a file at N times speed\n"
				"  -config=/path/settings.toml Override settings path\n"
				"  -font=/path/font.ttf        Use a system font file\n"
				"  -wayland | -x11             Force a window system instead of auto-detecting\n"
				"  -smoke-frames=N             Render N frames then exit (test only)\n"
				"  -screenshot=/path/image.ppm Save the last smoke frame (test only)\n"
				"  -self-test                  Run renderer/input regressions and exit\n"
				"  -live-test                  Test independent live mapping producers\n"
				"  -check-runtime              Check system runtime libraries without opening a window\n"
				"  -settings-test=PHASE        Persistence regression (write/read/disable/read-disabled/manual/read-manual/close/read-close)\n"
				"Requires a Wayland session (including WSLg) or an X11 display, plus OpenGL 3.3.\n"
				"The window system follows WAYLAND_DISPLAY, then DISPLAY, unless forced.\n"
				"Wheel: scroll; Shift+wheel: zoom; Ctrl+wheel: font/lane size.\n"
				"Left/middle drag: pan; double-click: pin; right click: menu; F1: help; Esc: dismiss/clear.");
			return 0;
		}
		else if (!std::strncmp(arg,"-file=",6)) { options.file = arg+6; options.listen = false; }
		else if (!std::strncmp(arg,"-named=",7)) { options.named = arg+7; options.listen = false; }
		else if (!std::strcmp(arg,"-listen")) options.listen = true;
		else if (!std::strncmp(arg,"-listen=",8)) { options.channel = arg+8; options.listen = true; }
		else if (!std::strncmp(arg,"-config=",8)) options.config = arg+8;
		else if (!std::strncmp(arg,"-font=",6)) options.font = arg+6;
		else if (!std::strncmp(arg,"-screenshot=",12)) options.screenshot = arg+12;
		else if (!std::strcmp(arg,"-wayland")) options.display = uba::VisualizerLinuxDisplay::Wayland;
		else if (!std::strcmp(arg,"-x11")) options.display = uba::VisualizerLinuxDisplay::X11;
		else if (!std::strcmp(arg,"-check-runtime")) checkRuntime = true;
		else if (!std::strcmp(arg,"-self-test")) options.selfTest = true;
		else if (!std::strcmp(arg,"-live-test")) options.liveTest = true;
		else if (!std::strncmp(arg,"-settings-test=",15)) options.settingsTest = arg+15;
		else if (!std::strncmp(arg,"-replay=",8) || !std::strncmp(arg,"-smoke-frames=",14))
		{
			const char* number = std::strchr(arg,'=')+1;
			char* end = nullptr;
			unsigned long value = std::strtoul(number,&end,10);
			if (!*number || *number == '-' || *end || !value || value > UINT_MAX)
			{ std::fprintf(stderr,"Invalid numeric argument: %s\n",arg); return 2; }
			if (arg[1]=='r') options.replay = unsigned(value); else options.smokeFrames = unsigned(value);
		}
		else { std::fprintf(stderr,"Unknown argument: %s (use --help)\n",arg); return 2; }
	}
	if (checkRuntime)
	{
		// Only the selected window system's libraries are checked, so this answers
		// "can the visualizer run here" for the host it would actually pick.
		auto display = uba::ResolveVisualizerLinuxDisplay(options.display);
		uba::VisualizerLinuxLibraries libraries;
		std::string error;
		if (!libraries.Load(error,display)) { std::fprintf(stderr,"%s\n",error.c_str()); return 1; }
		std::printf("Linux visualizer system runtime libraries and entry points are available (%s).\n",
			uba::VisualizerLinuxDisplayName(display));
		return 0;
	}
	if ((!options.file.empty() && !options.named.empty()) || (options.replay && options.file.empty()) ||
		(!options.screenshot.empty() && !options.smokeFrames))
	{ std::fputs("Use one trace source; -replay requires -file; -screenshot requires -smoke-frames.\n",stderr); return 2; }
	if (options.selfTest && !options.smokeFrames) options.smokeFrames = 3;
	if (!options.settingsTest.empty())
	{
		bool writes=options.settingsTest=="write"||options.settingsTest=="disable"||options.settingsTest=="manual"||options.settingsTest=="close";
		bool reads=options.settingsTest=="read"||options.settingsTest=="read-disabled"||options.settingsTest=="read-manual"||options.settingsTest=="read-close";
		if ((!writes&&!reads)||(writes&&options.config.empty())||options.selfTest||options.liveTest)
		{ std::fputs("Invalid settings-test phase; writing phases require an explicit isolated -config path.\n",stderr); return 2; }
		// The write phase exits when the normal idle-save timer actually fires.
		// Other phases use ordinary close handling after two rendered frames.
		options.smokeFrames=options.settingsTest=="write"?0:2;
	}
	if (options.liveTest)
	{
		if (!options.file.empty() || !options.named.empty() || options.smokeFrames)
		{ std::fputs("-live-test uses its own channel and event-driven exit; do not combine with trace or smoke options.\n",stderr); return 2; }
		options.listen = true;
		options.channel = "UbaVisualizerLiveTest_" + std::to_string(getpid());
	}
	return uba::RunVisualizerLinux(options);
}
