// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Plugin, PluginMount } from "../pluginTypes";
import { TestSessionView, TestSessionViewAll, BuildHealthTestSessionView, routePath } from "./components/AutomatedTestSession";

class AutomatedTestSessionPlugin implements Plugin {

    name = "Automated Test Session";
    components = [
        {
            mount: PluginMount.TestReportPanel,
            component: TestSessionView,
            id: "Automated Test Session"
        },
        {
            mount: PluginMount.BuildHealthSummary,
            component: BuildHealthTestSessionView,
        }
    ];
    routes = [
        {
            path: routePath,
            component: TestSessionViewAll
        }
    ];
}

const automatedTestSessionPlugin = new AutomatedTestSessionPlugin();
export default automatedTestSessionPlugin;

