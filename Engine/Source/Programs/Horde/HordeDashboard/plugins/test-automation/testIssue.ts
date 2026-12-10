// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { action, makeObservable, observable, when } from "mobx";
import { TestNameRef, TestPhaseRef, TestDataVersionRegistrar, defaultQueryWeeks, MetadataRef } from "./testData";
import { TestPhaseOutcome } from "./api";
import dashboard from "horde/backend/Dashboard";

type TestIssueId = string;
type TestId = string;
type PhaseId = string;

export class TestPhaseOutcomeEntry {
    constructor(streamId: string, outcome: TestPhaseOutcome, fingerprint?: string, commitId?: string) {
        this.streamId = streamId;
        this.outcome = outcome;
        this.errorFingerprint = fingerprint;
        this.commitId = commitId;
        this.isCurrent = false;
    }

    streamId: string;
    errorFingerprint?: string;
    outcome: TestPhaseOutcome;
    commitId?: string;
    isCurrent: boolean;
}

export class TestPhaseOutcomeChain {
    constructor(streamId: string, phase: TestPhaseRef, meta: MetadataRef) {
        this.streamId = streamId;
        this.phase = phase;
        this.meta = meta;
        this._chain = [];
    }

    addEntry(streamId: string, outcome: TestPhaseOutcome, fingerprint?: string, commitId?: string) {
        const entry = new TestPhaseOutcomeEntry(streamId, outcome, fingerprint, commitId);
        entry.isCurrent = streamId === this.streamId;
        this._chain.push(entry);
    }

    get chain() {
        return this._chain;
    }

    streamId: string;
    phase: TestPhaseRef;
    meta: MetadataRef;
    private _chain: TestPhaseOutcomeEntry[];
}

export class TestIssue {
    constructor(errorFingerprints: string[], id?: string, startDate?: Date) {
        this.id = id;
        this.errorFingerprints = errorFingerprints;
        this.startDate = startDate ?? new Date();
        makeObservable(this)
    }

    clone(): TestIssue {
        const clone = Object.assign(Object.create(Object.getPrototypeOf(this)), this);
        clone.errorFingerprints = this.errorFingerprints?.slice();
        clone.jobIssueIds = this.jobIssueIds?.slice();
        clone.phases = this.phases?.slice();
        return clone;
    }

    matchFingerprint(errorFingerprint: string): boolean {
        return this.errorFingerprints.some(e => e === errorFingerprint);
    }

    matchPhase(phaseId: string): boolean {
        return this.phases?.some(p => p.phaseId === phaseId) ?? false;
    }

    matchTest(testId: string): boolean {
        return this.phases?.some(p => p.testId === testId) ?? false;
    }

    isMatch(errorFingerprint: string, phaseIds: string[]) {
        return this.matchFingerprint(errorFingerprint) && phaseIds.some(p => this.matchPhase(p));
    }

    isExactMatch(errorFingerprint: string, phaseIds: string[]) {
        return this.matchFingerprint(errorFingerprint) && phaseIds.every(p => this.matchPhase(p));
    }


    get isProxy() { return isTestIssueProxy(this) }
    get key() { return this.id ?? this.errorFingerprints.at(0)! }
    get displayName() {
        if (!!this.externalIssueKey) {
            return this.externalIssueKey;
        }
        if (this.jobIssueIds && this.jobIssueIds.length > 0) {
            return this.jobIssueIds[0].toString();
        }
        if (this.errorFingerprints.length === 1) {
            return `!${this.errorFingerprints[0]}`;
        }
        return this.errorFingerprints.map(f => '!' + f.slice(0, 2)).join(', ');
    }
    get status() { return getTestIssueStatus(this) }

    id?: TestIssueId;
    errorFingerprints: string[];
    startDate: Date;
    summary?: string;
    notes?: string;
    jobIssueIds?: number[];
    externalIssueKey?: string;
    phases?: { testId: TestId; phaseId: PhaseId }[];

    @observable
    updated: number = 0;

    @action
    setUpdated() { this.updated++ }
    subscribeUpdated() { if (this.updated) { } }
    async commit() { this.setUpdated(); return true } /** harmonize with TestIssueProxy interface */
}

export abstract class TestIssueProxy {
    constructor(item: TestIssue, storage?: ITestIssueData) {
        this._item = item;
        this._storage = storage;
        makeObservable(this);
    }

    abstract post(newEntry?: TestIssue): Promise<boolean>;
    abstract get version(): number;

    async commit(): Promise<boolean> {
        if (!this._transient) {
            console.error(`Tried to post Test issue ${this.displayName} without any changes`);
            return false;
        }

        const result = await this.post(this._transient);
        if (result) this._transient = undefined;
        return result;
    }

    protected _getOrCreateTransient() {
        if (!this._transient) this._transient = this._item.clone();
        return this._transient;
    }

    async disband(): Promise<boolean> {
        this.phases = [];
        return await this.commit();
    }

    get isDirty() {
        return !!this._transient;
    }

    get id() { return this._item.id }
    get errorFingerprints() { return (this._transient ?? this._item).errorFingerprints }
    get startDate() { return this._item.startDate }
    get summary() { return (this._transient ?? this._item).summary}
    get notes() { return (this._transient ?? this._item).notes }
    get jobIssueIds() { return (this._transient ?? this._item).jobIssueIds }
    get externalIssueKey() { return (this._transient ?? this._item).externalIssueKey }
    get phases() { return (this._transient ?? this._item).phases }
    get displayName() { return (this._transient ?? this._item).displayName }

    set errorFingerprints(value: string[]) { this._getOrCreateTransient().errorFingerprints = value; this.setUpdated(); }
    set jobIssueIds(value: number[] | undefined) { this._getOrCreateTransient().jobIssueIds = value; this.setUpdated(); }
    set summary(value: string | undefined) { this._getOrCreateTransient().summary = value; this.setUpdated(); }
    set notes(value: string | undefined) { this._getOrCreateTransient().notes = value; this.setUpdated(); }
    set externalIssueKey(value: string | undefined) { this._getOrCreateTransient().externalIssueKey = value; this.setUpdated(); }
    set phases(value: {phaseId: string, testId: string}[] | undefined) { this._getOrCreateTransient().phases = value; this.setUpdated(); }

    matchFingerprint(errorFingerprint: string): boolean {
        return (this._transient ?? this._item).matchFingerprint(errorFingerprint);
    }

    matchPhase(phaseId: string): boolean {
        return (this._transient ?? this._item).matchPhase(phaseId);
    }

    matchTest(testId: string): boolean {
        return (this._transient ?? this._item).matchTest(testId);
    }

    isMatch(errorFingerprint: string, phaseIds: string[]) {
        return (this._transient ?? this._item).isMatch(errorFingerprint, phaseIds);
    }

    isExactMatch(errorFingerprint: string, phaseIds: string[]) {
        return (this._transient ?? this._item).isExactMatch(errorFingerprint, phaseIds);
    }

    get isProxy() { return isTestIssueProxy(this) }
    get status() { return getTestIssueStatus(this) }
    get key() { return (this._transient ?? this._item).key }

    protected _item: TestIssue;
    protected _transient?: TestIssue;
    protected _storage?: ITestIssueData;

    @observable
    updated: number = 0;

    @action
    setUpdated() { this.updated++ }
    subscribeUpdated() { if (this.updated) { } }
}

export type TestIssueType = TestIssue | TestIssueProxy;
export const isTestIssueProxy = (item: TestIssueType): item is TestIssueProxy => !!(item as TestIssueProxy).version;
const getTestIssueStatus = (item: TestIssueType): string => {
    if (!!item.externalIssueKey) {
        return dashboard.externalIssueService?.name ?? "Tracked";
    }
    if (item.jobIssueIds && item.jobIssueIds.length > 0) {
        return 'Open';
    }
    if (!item.isProxy) {
        return 'New';
    }
    return 'Ack';
}

export class MapSet<U> {
    constructor() { }

    get(key: string): Set<U> {
        let value: Set<U> | undefined = this._map.get(key);
        if (!value) {
            value = new Set<U>();
            this._map.set(key, value);
        } 
        return value;
    }

    has(key: string): boolean {
        return this._map.has(key);
    }

    entries() { return this._map.entries() }
  
    filter(predicate: (item: [string, Set<U>]) => boolean) {
        return Array.from(this._map).filter(predicate);
    }

    private _map: Map<string, Set<U>> = new Map();
}

export interface ITestIssueData {

    indexTestIssue(issue: TestIssueProxy);
    unindexTestIssue(issue: TestIssueProxy, phases?: { testId: TestId; phaseId: PhaseId }[]);

}

async function executeInChunks<T, U>(
        items: T[],
        fn: (item: T) => Promise<U>,
        concurrency: number,
        onError?: (item: T, reason: unknown) => void
    ): Promise<U[]> {
    const results: any[] = [];
    const executing: Promise<void>[] = [];

    for (const item of items) {
        const promise = fn(item)
            .then(result => { results.push(result); })
            .catch(reason => { onError?.(item, reason) })
            .finally(() => { executing.splice(executing.indexOf(promise), 1) });

        executing.push(promise);

        if (executing.length >= concurrency) {
            await Promise.race(executing);
        }
    }

    await Promise.all(executing);
    return results;
}

class TestIssueHandler implements ITestIssueData {

    constructor() {
        makeObservable(this);
    }

    async query(tests?: TestNameRef[], phases?: TestPhaseRef[], fingerprints?: string[]) {

        if (!tests?.length && !phases?.length && !fingerprints?.length) {
            console.error("Can't query test issues without test id, phase id or error fingerprint.");
            return;
        }

        if (this.queryLoading) {
            await when(() => !this.queryLoading);
        }

        const toFetchTests = !!tests? Array.from((new Set(tests)).difference(this._fetchedTests)) : undefined;
        const toFetchPhases = !!phases? Array.from((new Set(phases)).difference(this._fetchedPhases)) : undefined;

        if (!toFetchTests?.length && !toFetchPhases?.length && !fingerprints?.length) {
            // everything was already fetched
            return;
        }

        const queryWeeks = defaultQueryWeeks;

        this.setQueryLoading(true);

        try {
            for (const fetcherVersion of TestDataVersionRegistrar.manifest) {
                console.debug(`Fetching from version ${fetcherVersion.version} test issues`)
                await fetcherVersion.fetchTestIssues(this, queryWeeks, toFetchTests, toFetchPhases, fingerprints);
            }

            if (!phases) {
                tests?.forEach(test => this._fetchedTests.add(test));
            }
            phases?.forEach(phase => this._fetchedPhases.add(phase));
        } finally {
            this.setQueryLoading(false);
        }    
    }

    async post(issue: TestIssue, test: TestNameRef) {
        const version = test.version;

        const fetcher = TestDataVersionRegistrar.manifest.find(f => f.version === version);
        if (!fetcher) {
            console.error(`No matching fetcher version ${version} for posting issue`);
            return;
        }

        return await fetcher.postNewTestIssue(this, issue);
    }

    async queryLatestOutcomes(streamIds: string[], phases: TestPhaseRef[]) {
        if (phases.length === 0 || streamIds.length === 0) {
            return;
        }
        const version = phases[0].version;

        const queryWeeks = defaultQueryWeeks;

        const fetcher = TestDataVersionRegistrar.manifest.find(f => f.version === version);
        if (!fetcher) {
            console.error(`No matching fetcher version ${version} for phase outcomes`);
            return;
        }

        try {
            for(const streamId of streamIds) {
                const phasesToFetched = phases.filter(phase => !this._fetchedPhaseOutcomes.get(phase.id)?.some(o => o.streamId === streamId) );
                if (phasesToFetched.length > 0) {
                    this.setQueryPhaseOutcomesLoading(true);

                    const results = await executeInChunks(
                        phasesToFetched,
                        (phase: TestPhaseRef) => fetcher.fetchPhaseLatestOutcomes(streamId, phase, queryWeeks),
                        10
                    );

                    results.forEach(outcomes => {
                        if (outcomes.length > 0) {
                            const phase = outcomes[0].phase;
                            const cachedOutcomes = this._fetchedPhaseOutcomes.get(phase.id) ?? []
                            this._fetchedPhaseOutcomes.set(phase.id, cachedOutcomes.concat(outcomes));
                        }
                    });
                }
            }
        } finally {
            this.setQueryPhaseOutcomesLoading(false);
        }
    }

    getAllIssuesByTestId(testId: string) {
        return Array.from(this.testIssuesByTestId.get(testId)).map(i => this.testIssues.get(i)!);
    }

    getAllIssuesByPhaseId(phaseId: string) {
        return Array.from(this.testIssuesByPhaseId.get(phaseId)).map(i => this.testIssues.get(i)!);
    }

    getAllLatestPhaseOutcomes(phaseIds: string[], streamId?: string) {
        const output: Map<PhaseId, TestPhaseOutcomeChain[]> = new Map();
        phaseIds.forEach(phaseId => {
                const data = this._fetchedPhaseOutcomes.get(phaseId);
                if (!!data) {
                    output.set(phaseId, data.filter(o => !streamId || o.streamId === streamId));
                }
            });
        return output;
    }

    indexTestIssue(issue: TestIssueProxy) {
        if (!issue.id) {
            console.error("Issue has no id");
            return;
        }
        this.testIssues.set(issue.id!, issue);
        issue.phases?.forEach(phase => {
            this.testIssuesByTestId.get(phase.testId).add(issue.id!);
            this.testIssuesByPhaseId.get(phase.phaseId).add(issue.id!);
        });
        this.setIndexUpdated();
    }

    unindexTestIssue(issue: TestIssueProxy, phases: { testId: TestId; phaseId: PhaseId }[]) {
        if (!issue.id) {
            console.error("Issue has no id");
            return;
        }
        if (!issue.phases?.length) {
            // completely remove only if issue has no phase
            this.testIssues.delete(issue.id);
        }
        const touchedTestIds = new Set<string>();
        phases?.forEach(phase => {
            touchedTestIds.add(phase.testId);
            this.testIssuesByPhaseId.get(phase.phaseId).delete(issue.id!);
        });
        touchedTestIds.difference(new Set(issue.phases?.map(p => p.testId)))
            .forEach(testId => {
                this.testIssuesByTestId.get(testId).delete(issue.id!);
            });
        this.setIndexUpdated();
    }

    @observable
    indexUpdated: number = 0;

    @action
    private setIndexUpdated() {
        this.indexUpdated++;
    }
    subscribeToIndexUpdate() {
        if (this.indexUpdated) { }
    }

    @observable
    queryLoading: boolean = false;

    @action
    setQueryLoading(value: boolean) {
        this.queryLoading = value;
    }

    subscribeToQueryLoading() {
        if (this.queryLoading) { }
    }

    @observable
    queryPhaseOutcomesLoading: boolean = false;

    @action
    setQueryPhaseOutcomesLoading(value: boolean) {
        this.queryPhaseOutcomesLoading = value;
    }

    subscribeToQueryPhaseOutcomesLoading() {
        if (this.queryPhaseOutcomesLoading) { }
    }

    testIssuesByTestId: MapSet<TestIssueId> = new MapSet();
    testIssuesByPhaseId: MapSet<TestIssueId> = new MapSet();
    testIssues: Map<TestIssueId, TestIssueProxy> = new Map();

    private _fetchedTests: Set<TestNameRef> = new Set();
    private _fetchedPhases: Set<TestPhaseRef> = new Set();
    private _fetchedPhaseOutcomes: Map<PhaseId, TestPhaseOutcomeChain[]> = new Map();

}

export const testIssueHandler = new TestIssueHandler();
