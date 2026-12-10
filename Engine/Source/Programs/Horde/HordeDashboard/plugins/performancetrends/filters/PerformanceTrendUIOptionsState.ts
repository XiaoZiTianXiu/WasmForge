// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { makeObservable, observable } from "mobx";

export type GroupByOption =
    | 'platform'
    | 'stream'
    | 'testType'
    | 'platform+stream'
    | 'platform+testType'
    | 'stream+testType'
    | 'platform+stream+testType';

/**
 * The state object for UI options on the Performance Trend dashboard.
 * @todo This is a code-sharing candidate between Performance Trends and Build Health.
 */
export class PerformanceTrendUIOptionsState {
    @observable curveGraphLine: boolean = false;
    @observable groupByOption: GroupByOption = 'platform+stream';

    /**
     * Enabled viewable properties keyed by "{testType}::{propertyKey}".
     * Value is the property key for display purposes.
     */
    @observable enabledViewableProperties: Record<string, string> = {};

    constructor() {
        makeObservable(this);
    }
}