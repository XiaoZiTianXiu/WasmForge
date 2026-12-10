// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { CommandBar, CommandBarButton, DefaultButton, DetailsList, DetailsListLayoutMode, Dialog, DialogFooter, DialogType, DirectionalHint, FontIcon, HoverCard, HoverCardType, IColumn, ICommandBarItemProps, IconButton, IContextualMenuItem, IDetailsHeaderProps, IDetailsRowProps, IPlainCardProps, IRenderFunction, Link, mergeStyleSets, MessageBar, MessageBarType, Modal, PrimaryButton, ScrollablePane, Selection, SelectionMode, Spinner, SpinnerSize, Stack, Sticky, StickyPositionType, Text, TextField } from "@fluentui/react";
import { observer } from "mobx-react-lite";
import React, { useCallback, useEffect, useMemo, useState } from "react";
import { defaultQueryWeeks, MetadataRef, TestDataHandler, TestMetaStatus, TestPhaseRef, TestPhaseStatus, TestSessionResult } from "./testData";
import { MapSet, TestIssue, TestIssueProxy, TestIssueType, TestPhaseOutcomeChain, TestPhaseOutcomeEntry, isTestIssueProxy, testIssueHandler } from "./testIssue";
import dashboard, { StatusColor } from "horde/backend/Dashboard";
import { EditableTextField, getPhaseOutcomeColor, getStatusColors, phaseFiltersContext } from "./testAutomationCommon";
import { projectStore } from "horde/backend/ProjectStore";
import { action, makeObservable, observable } from "mobx";
import { StreamData } from "horde/backend/Api";
import { EventLevel } from "./testEventsModel";
import { getHordeTheme } from "horde/styles/theme";
import { getHordeStyling } from "horde/styles/Styles";
import { TestPhaseOutcome } from "./api";
import { PhaseEventsPane } from "./testAutomationEvents";
import { JobContext } from "./phaseCompare";
import { ChangeButton } from "horde/components/ChangeButton";

const maxNumberOfErrorEvents = 5;
const maxSizeOfErrorEvent = 300;
const maxDays = defaultQueryWeeks * 7;

const sectionTitleBackground = () => dashboard.darktheme? "#67676722" : "#8f8f8f68";

const issueStyles = {
    linkTag: {
        backgroundColor: "#67676748",
        padding: '4px 9px',
        borderRadius: 11
    },
    phaseTag: {
        backgroundColor: "#67676748",
        padding: '3px 5px',
        borderRadius: 5
    }
}

let _customClasses: any;
const getCustomClasses = () => {

   const theme = getHordeTheme();
   const { modeColors } = getHordeStyling();

   const background = dashboard.darktheme ? modeColors.background : "#FAF9F9";

   const customClasses = _customClasses ?? mergeStyleSets({
      actionBar: {
         backgroundColor: background,
         fontSize: "12px !important",
         ':hover': {
            filter: dashboard.darktheme ? undefined : "brightness(95%)",
         },
         selectors: {
            '.ms-Button': {
               minWidth: 64,
               height: 32
            },
            '.ms-Icon': {
               fontSize: "12px !important"
            },
            '.ms-Button:hover': {
               backgroundColor: dashboard.darktheme ? theme.palette.neutralLight : undefined
            },
            '.ms-CommandBar': {
               backgroundColor: background
            },
            '.ms-Button--commandBar': {
               backgroundColor: background
            },
         }
      },
      container: {
         selectors: {
            '.ms-List-cell:nth-child(even)': {
               background: "rgb(230, 229, 229)",
            },
            '.ms-List-cell:nth-child(odd)': {
               background: "#FFFFFF",
            }
         }
      }

   });

   _customClasses = customClasses;
   return customClasses;
}

class TestIssueContext {
    constructor(handler: TestDataHandler, status: TestMetaStatus) {
        this._dataHandler = handler;
        this.testStatus = status;
        this._unAcknowlegeIssues = [];
        this._cached_summary = new Map();
        makeObservable(this);
        this.init();
    }

    init() {
        this._latestSessions = this.testStatus.getMetadataLastSessions().map(([, session]) => session);
        this.gatherFromPhases();
    }

    gatherFromPhases() {
        this._errorFingerprintsMap = new MapSet<string>();
        this._phasesWithError = new Set<TestPhaseRef>();
        if (!this.phases) {
            this._dataHandler.queryTestPhases(this.testStatus).then(() => this.gatherFromPhases());
        } else {
            this._latestSessions.forEach(session => {
                session.errorFingerprints?.forEach((phases, fingerprint) => {
                    const phaseSet = this._errorFingerprintsMap.get(fingerprint);
                    phases.forEach(key => {
                        const phaseRef = this.phases?.get(key);
                        if (!!phaseRef) {
                            this._phasesWithError.add(phaseRef);
                            phaseSet.add(phaseRef.id);
                        } else {
                            console.debug(`Missing phase ref for phase key: ${key}`);
                        }
                    });
                });
            });
            this.setUpdated();
        }
    }

    setSession(sessionId: string, meta: MetadataRef) {
        this._selectedSession = this.testStatus.sessions.get(meta)?.history.find(s => s.id == sessionId)
    }

    walkAllLatestPhaseOutcomes(callback: (phaseChain: TestPhaseOutcomeChain, chainEntry: TestPhaseOutcomeEntry) => void, phaseIds: string[], streamId?: string) {
        const outcomes = testIssueHandler.getAllLatestPhaseOutcomes(phaseIds, streamId);
        outcomes?.forEach((outcomeChains, ) => {
            outcomeChains.forEach(chain => {
                chain.chain.forEach(entry => callback(chain, entry));
            })
        });
    }

    findFromLatestPhaseOutcomes(callback: (phaseChain: TestPhaseOutcomeChain, chainEntry: TestPhaseOutcomeEntry) => boolean, phaseIds: string[], streamId?: string) {
        const outcomes = testIssueHandler.getAllLatestPhaseOutcomes(phaseIds, streamId);
        let foundEntry: TestPhaseOutcomeEntry | undefined;
        outcomes?.forEach((outcomeChains, ) => {
            if (!!foundEntry) return;
            outcomeChains.some(chain => {
                chain.chain.some(entry => {
                    if (callback(chain, entry)) foundEntry = entry;
                    return !!foundEntry;
                });
                return !!foundEntry;
            })
        });
        return foundEntry;
    }

    async findAllPhaseStatus(issue: TestIssueType) {
        const phaseIds = new Set(issue.phases?.map(p => p.phaseId));
        if (!phaseIds.size || !this.phases) return [];

        const fingerprints = new Set(issue.errorFingerprints);
        const streamId = this._dataHandler.stream;

        const outcomes = testIssueHandler.getAllLatestPhaseOutcomes(Array.from(phaseIds), streamId);

        const testDataIds = new Set<string>();
        outcomes.forEach(chains => {
            chains.forEach(chain => {
                const entry = chain.chain.find(e => e.isCurrent) ?? chain.chain.find(e => e.streamId === streamId);
                if (!entry?.errorFingerprint || !fingerprints.has(entry.errorFingerprint)) return;
                const session = this.testStatus.sessions.get(chain.meta)?.history.find(s => s.commitId === entry.commitId);
                if (session?.testDataId) {
                    testDataIds.add(session.testDataId);
                }
            });
        });

        const sessions = await Promise.all(
            Array.from(testDataIds).map(testDataId => this._dataHandler.queryTestData(testDataId))
        );

        return sessions.flatMap(session => session?.phases
                        .filter(p => !!p.errorFingerprint
                                        && fingerprints.has(p.errorFingerprint)
                                        && !!this.phases?.get(p.key)
                                        && phaseIds.has(this.phases.get(p.key)!.id)) ?? []);
    }

    async findFirstPhaseStatus(issue: TestIssueType, fingerprints?: string[]) {
        // find a phase that reported the same failure
        fingerprints = !fingerprints? issue.errorFingerprints : fingerprints;
        let phaseKey : string | undefined;
        const testdataId = this._latestSessions.find(session => {
            if (!session.errorFingerprints) return false;
            phaseKey = session.errorFingerprints.entries()
                        .find(([e,]) => fingerprints.indexOf(e) >= 0)?.[1]
                            .find(key => {
                                const phase = this.phases?.get(key);
                                return !!phase && issue.matchPhase(phase.id);
                            }
                        );
            return !!phaseKey;
        })?.testDataId;
        if (!!testdataId) {
            // navigate to phase details
             const details = await this._dataHandler.queryTestData(testdataId);
             if (!details) return;
            const phaseDetails = details.phases.find(p => p.key === phaseKey);
            return phaseDetails;
        }
    }

    async fetchErrorSummary(issue: TestIssueType, fingerprints?: string[]) {
        const key = `${issue.key}${!fingerprints? '' : fingerprints.join()}`;
        if (this._cached_summary.has(key)) {
            return this._cached_summary.get(key)!;
        }
        const phaseDetails = await this.findFirstPhaseStatus(issue, fingerprints);
        if (!phaseDetails) return;
        const events = await phaseDetails.fetchEventStream();
        if (!events) return;
        // aggregate the message
        let count = 0;
        const message = events.filter(
                                e => (e.level === EventLevel.Critical || e.level === EventLevel.Error)
                                    && count++ < maxNumberOfErrorEvents
                            ).map(e => e.message.slice(0, maxSizeOfErrorEvent)).join('\n');
        this._cached_summary.set(key, message);
        return message;
    }

    setKnownIssues(issues: TestIssueProxy[]) {
        this._knownIssues = issues;
        this.updateUnAcknowledgeIssues();
    }

    async acknowledgeIssue(issue: TestIssue) {
        const newProxy = await testIssueHandler.post(issue, this.testStatus.test);
        if(!!newProxy) {
            this._knownIssues?.splice(0, 0, newProxy);
            this.setUpdated();
            this.removeUnAcknowledgeIssue(issue);
        }
    }

    async disbandIssue(issue: TestIssueType) {
        if (isTestIssueProxy(issue)) {
            // unlink issue
            await issue.disband()

            if (!!issue.id) {
                console.debug(`Test issue ${issue.displayName} id was not reset after disband`);
            }
            this.removeKnownIssue(issue as TestIssueProxy);
        } else {
            this.removeUnAcknowledgeIssue(issue as TestIssue);
        }
    }

    private removeKnownIssue(issue: TestIssueProxy) {
        const index = this._knownIssues?.indexOf(issue);
        if (index !== undefined && index >= 0) {
            this._knownIssues?.splice(index, 1);
            this.updateUnAcknowledgeIssues();
        }
    }

    private removeUnAcknowledgeIssue(issue: TestIssue) {
        const index = this._unAcknowlegeIssues.indexOf(issue);
        if (index >= 0) {
            this._unAcknowlegeIssues?.splice(index, 1);
            this.setUpdated();
        }
    }

    updateUnAcknowledgeIssues() {
        this._unAcknowlegeIssues = this.errorFingerprints.entries().map(([fingerprint, phases]) => {
                const matchingKnownIssues = this._knownIssues?.filter(k => k.matchFingerprint(fingerprint));
                if (!matchingKnownIssues) return;
                const unMatchedPhases = phases.values().filter(pid => !matchingKnownIssues.some(k => k.matchPhase(pid))).toArray();
                if (!unMatchedPhases.length) return;
                if (!!this._unAcknowlegeIssues) {
                    // look if previous un-acknowledge issue list does contain the fingerprint.
                    const issue = this._unAcknowlegeIssues.find(i => i.isExactMatch(fingerprint, unMatchedPhases));
                    if (!!issue) return issue;
                }
                const issue = new TestIssue([fingerprint]);
                issue.phases = unMatchedPhases.map(phaseId => ({ testId: this.testStatus.test.id, phaseId: phaseId }));
                return issue;
            }).filter(i => !!i).toArray();
        this.setUpdated();
    }

    openPhaseView(phase: TestPhaseStatus) {
        this._dataHandler.setSearchParam('session', phase.testSession!.testDataId!);
        this._dataHandler.setSearchParam('phase', phase.key);
    }

    getAllStreamsWithResult() {
        return this._dataHandler.getStreamsWithTest(this.testStatus.test);
    }

    getAllProjectsWithResult() {
        const projects = new Set(
            this.getAllStreamsWithResult()
                .map(s => projectStore.projectByStreamId(s))
                .filter(p => !!p)
        );
        return Array.from(projects);
    }

    getAllOtherMainStreams() {
        const statusProject = projectStore.projectByStreamId(this._dataHandler.stream!);
        return this.getAllProjectsWithResult()
                .filter(p => p !== statusProject)
                .map(p => p.streams!.find(s => s.name === 'Main')?.id ?? p.streams!.at(0)!.id);
    }

    setOnFilterChangeCallback(callback?: () => void) {
        this._onFilterChangeCallback = callback;
    }
    triggerOnFilterChangeCallback() {
        this._onFilterChangeCallback?.();
    }

    setOnDismissCallback(callback?: () => void) {
        this._onDismissCallback = callback;
    }
    triggerOnDismissCallback() {
        this._onDismissCallback?.();
    }

    get phases() { return this.testStatus.test.phases }
    get latestSessions() { return this._latestSessions }
    get selectedSession() { return this._selectedSession }
    get errorFingerprints() { return this._errorFingerprintsMap }
    get phasesWithError() { return this._phasesWithError }
    get knownIssues() { return this._knownIssues }
    get unAcknowlegeIssues() { return this._unAcknowlegeIssues }
    get allIssues(): TestIssueType[] { return !this.knownIssues? [] : [...this.unAcknowlegeIssues, ...this.knownIssues] }
    get isKnownIssuesLoaded() { return !!this._knownIssues }

    @observable
    updated: number = 0;
    @action
    setUpdated() {
        this.updated += 1;
    }
    subscribeUpdate() {
        if (this.updated) { }
    }

    get phaseQueryLoading() { return this._dataHandler.phaseQueryLoading }
    get testDataQueryLoading() { return this._dataHandler.testDataQueryLoading }

    testStatus: TestMetaStatus;

    private _dataHandler: TestDataHandler;
    private _latestSessions: TestSessionResult[];
    private _selectedSession?: TestSessionResult;
    private _errorFingerprintsMap: MapSet<string>;
    private _phasesWithError: Set<TestPhaseRef>;
    private _unAcknowlegeIssues: TestIssue[];
    private _knownIssues?: TestIssueProxy[];
    private _onFilterChangeCallback?: () => void;
    private _onDismissCallback?: () => void;

    private _cached_summary: Map<string, string>;
}

interface IObjectWithKey {
    key?: string | number;
}

class Flag<T = IObjectWithKey> {
    constructor(item: T, initialValue?: boolean) {
        makeObservable(this);
        this._flag = !!initialValue;
        this._item = item as IObjectWithKey
    }

    get item(): T {
        return this._item as T;
    }

    get key() {
        return this._item.key;
    }

    flag() {
        return this._flag;
    }

    @observable
    private _flag: boolean = false;
    @action
    toggle(value?: boolean) {
        this._flag = value === undefined? !this._flag : value;
    }

    private _item: IObjectWithKey
}

const onRenderDetailsHeader: IRenderFunction<IDetailsHeaderProps> = (props, defaultRender) => {
    if (!defaultRender) {
        return null;
    }
    return (
        <Sticky stickyPosition={StickyPositionType.Header}>
            {defaultRender(props)}
        </Sticky>
    );
}

const onRenderRowFactory = (context: TestIssueContext) => {
    const onRenderRow: IRenderFunction<IDetailsRowProps> = (props, defaultRender) => {
        if (!props || !defaultRender) {
            return null;
        }
        const item = props.item as Flag<TestIssueType>;
        return (
            <Stack styles={{
                root: {
                    marginBottom: 6,
                    borderLeft: "3px solid #00000000",
                    selectors: {
                        ':has(.expanded)' : {borderLeft: "3px solid #035da18c"}
                    }
                }
            }}>
                {defaultRender(props)}
                <TestIssuePhaseResults container={item} statusContext={context} />
            </Stack>
        );
    }

    return onRenderRow;
}

const TestIssuesView: React.FC<{ handler: TestDataHandler, status: TestMetaStatus, sessionId?: string, onFilterChange?: () => void, onDismiss?: () => void }> = observer(({handler, status, sessionId, onFilterChange, onDismiss}) => {
    const statusContext = useMemo(() => new TestIssueContext(handler, status), [handler, status]);
    const [selectionCount, setSelectedCount] = useState<number>(0);
    const [state, setState] = useState<{ message?: string, type?: MessageBarType, submitting?: boolean }>({});

    statusContext.setOnFilterChangeCallback(onFilterChange);
    statusContext.setOnDismissCallback(onDismiss);

    useEffect(() => {
        testIssueHandler.query([status.test])
            .then(() => {
                const fingerprints = new Set(statusContext.errorFingerprints.entries().map(([fingerprint, ]) => fingerprint));
                const allTestIssues = testIssueHandler.getAllIssuesByTestId(status.test.id);
                statusContext.setKnownIssues(allTestIssues.filter(i => i.errorFingerprints.some(f => fingerprints.has(f))));
            });
    }, [status, statusContext]);

    useEffect(() => {
        if (!!statusContext.phases) {
            const phases = Array.from(statusContext.phasesWithError);
            const streams = [handler.stream!, ...statusContext.getAllOtherMainStreams()];
            testIssueHandler.queryLatestOutcomes(streams, phases);
        }
    }, [statusContext, statusContext.phaseQueryLoading, handler]);

    statusContext.subscribeUpdate();

    const onSetFingerprintLink = useCallback(async (items: TestIssueType[]) => {
        state.message = undefined;
        state.type = undefined;

        if (items.length < 2) {
            state.message = "Not enough issues selected";
            state.type = MessageBarType.warning;
            state.submitting = false;
            setState({ ...state });
            return;
        }

        state.submitting = true;
        setState({ ...state });
        const target = items.filter(i => i.isProxy).sort((a, b) => (a.startDate?.getTime() ?? 0) - (b.startDate?.getTime() ?? 0)).at(0) ?? items.at(0)!;
        items = items.filter(i => i !== target);

        try {

            const fingerprints = new Set(target.errorFingerprints);
            const newFingerprints = new Set(items.flatMap(i => i.errorFingerprints));

            const phaseIds = new Set(target.phases?.map(p => p.phaseId));
            const newPhaseIds = new Set(items.flatMap(i => i.phases?.map(p => p.phaseId)));
            const diffPhaseIds = newPhaseIds.difference(phaseIds);

            if (newFingerprints.difference(fingerprints).size === 0 && diffPhaseIds.size === 0) {
                state.submitting = false;
                state.message = `Already part of Test Issue ${target.displayName}`;
                state.type = MessageBarType.warning;
                setState({ ...state });
                // re-evaluate un-acknowledge issues to clean stale issues
                statusContext.updateUnAcknowledgeIssues();

            } else {

                target.errorFingerprints = Array.from(fingerprints.union(newFingerprints));
                if (!target.phases) { target.phases = [] };
                if (diffPhaseIds.size > 0) {
                    const phases = items.flatMap(i => i.phases);
                    diffPhaseIds.forEach(phaseId => {
                        target.phases!.push(phases?.find(p => !!p && p.phaseId === phaseId)!);
                    });
                    target.setUpdated();
                }

                state.submitting = false;
                setState({ ...state });

                if (target.isProxy) {
                    await target.commit();
                } else {
                    await statusContext.acknowledgeIssue(target as TestIssue);
                }

                await Promise.all(items.map(item => statusContext.disbandIssue(item)));

            }
        } catch (reason) {

            state.submitting = false;
            state.message = reason as string;
            state.type = MessageBarType.error;
            setState({ ...state });
        }

    }, [state, statusContext]);

    const onFilterPhases = useCallback(() => {
        const fingerprints = new Set(selection.getSelection().flatMap(c => c.item.errorFingerprints));
        phaseFiltersContext.setFilteredFingerprints(statusContext.testStatus.test.id, fingerprints.values().toArray());
        statusContext.triggerOnFilterChangeCallback();
        statusContext.triggerOnDismissCallback();
    }, [statusContext]);

    const onRenderRow = useMemo(() => onRenderRowFactory(statusContext), [statusContext]);

    const issues: Flag<TestIssueType>[] = useMemo(() => statusContext.allIssues.map(i => new Flag(i)), [statusContext, statusContext.updated]);
    const columns = useMemo(() => getColumns(statusContext), [statusContext]);

    const selection = useMemo(() => new Selection({
        onSelectionChanged: () => { setSelectedCount(selection.getSelectedCount()) },
        getKey: (container: Flag<TestIssueType>, index?: number): string => {
            return container.item.key;
        }
    }), []);
    const customClasses = getCustomClasses();

    return <>
            <Stack horizontal style={{marginLeft: 0, marginTop: 0}}>
                <CommandBarButton
                    className={customClasses.actionBar}
                    styles={{ root: { padding: "10px 8px 10px 8px" } }}
                    iconProps={{ iconName: "Link" }}
                    disabled={selectionCount < 2 || state.submitting}
                    onClick={() => { onSetFingerprintLink(selection.getSelection().map(c => c.item)) }}
                    text={selectionCount < 2? "Link Issues": `Link ${selectionCount} Issues`}
                />
                <CommandBarButton
                    className={customClasses.actionBar}
                    styles={{ root: { padding: "10px 8px 10px 8px" } }}
                    iconProps={{ iconName: "Filter" }}
                    disabled={!selectionCount || state.submitting}
                    onClick={() => onFilterPhases()}
                    text="Filter Phases"
                />
            </Stack>
            {!!state.message &&
                <Stack style={{marginLeft: 10, marginTop: 0, maxWidth: 500}}>
                    <MessageBar messageBarType={state.type ?? MessageBarType.error} isMultiline={false}
                        onDismiss={() => setState({})}
                        > {state.message} </MessageBar>
                </Stack>
            }
            <Stack grow style={{height: '100%', position:'relative', marginTop: 0}}>
                { !!statusContext.knownIssues && !testIssueHandler.queryLoading &&
                    <ScrollablePane>
                        <DetailsList
                            styles={{ root: {overflowX: 'hidden !important'}}}
                            items={issues}
                            getKey={(container, index) => `issue-${container.item.key}-${index}`}
                            compact={true}
                            columns={columns}
                            isHeaderVisible={true}
                            selectionMode={SelectionMode.multiple}
                            selection={selection}
                            layoutMode={DetailsListLayoutMode.justified}
                            onRenderDetailsHeader={onRenderDetailsHeader}
                            onRenderRow={onRenderRow}
                        />
                    </ScrollablePane>
                }
                { testIssueHandler.queryLoading &&
                    <Stack horizontalAlign='center' style={{ width: "100%", position: "absolute", top: 24 }} tokens={{childrenGap: 8}}>
                        <Text style={{ fontSize: 24 }}>Loading Data</Text>
                        <Spinner size={SpinnerSize.large} />
                    </Stack>
                }
            </Stack>
        </>
});

export const testIssueColor = () => {
    const statusColor = dashboard.getStatusColors();
    return statusColor.get(StatusColor.User2);
}

export const issueBadgeBackground = (item: TestIssueType) => {
    const statusColor = dashboard.getStatusColors();
    if (!item.isProxy) {
        return statusColor.get(StatusColor.Waiting);
    }
    return statusColor.get(StatusColor.User2);
}

export const TestIssueStatus: React.FC<{ issue: TestIssueType }> = observer(({ issue }) => {

    issue.subscribeUpdated();

    const issueDays = useMemo(() => issue.isProxy? Math.floor((Date.now() - issue.startDate.getTime()) / (1000 * 60 * 60 * 24)) : 0, [issue]);

    return <Stack style={{ padding: 4, borderRadius: 4, backgroundColor: issueBadgeBackground(issue), cursor: 'default', position: 'relative' }} horizontal horizontalAlign="center" verticalAlign="center">
                <Text style={{overflow: 'hidden', whiteSpace: 'nowrap', color: 'white'}}>{issue.status}</Text>
                {!!issueDays &&
                    <Text style={{ fontSize: 8, position: 'absolute', color: 'white', userSelect: "none", top: -1, left: 1 }} title={`${issueDays} days since ack`}>{issueDays > maxDays? `${maxDays}+` : issueDays}</Text>
                }
            </Stack>
});


export const TestIssueDisplayNameSimple: React.FC<{ issue: TestIssueType }> = observer(({ issue }) => {

    issue.subscribeUpdated();

    const externalIssueUrl = issue.externalIssueKey && dashboard.externalIssueService? `${dashboard.externalIssueService.url}/browse/${issue.externalIssueKey}` : undefined;

    const textNode = <Text style={{textOverflow: 'ellipsis', overflow: 'hidden', whiteSpace: 'nowrap', cursor: !externalIssueUrl? 'default' : 'pointer'}}>{issue.displayName}</Text>;

    return <Stack horizontal verticalAlign="center" style={{ padding: 4 }}>
                    {!externalIssueUrl && textNode }
                    {!!externalIssueUrl && <Link href={externalIssueUrl} target="_blank">{textNode}</Link>}
            </Stack>
});

export const TestIssueSummarySimple: React.FC<{ issue: TestIssueType }> = observer(({ issue }) => {

    issue.subscribeUpdated();

    return <Stack horizontal verticalAlign="start" style={{ cursor: 'default', paddingTop: 4 }}>
                <Text style={{overflow: 'hidden', textOverflow: 'ellipsis', whiteSpace: 'nowrap'}}>{issue.summary}</Text>
            </Stack>
});

const TestIssueDisplayName: React.FC<{ issue: TestIssueType, statusContext: TestIssueContext }> = observer(({ issue, statusContext }) => {

    issue.subscribeUpdated();

    const externalIssueUrl = issue.externalIssueKey && dashboard.externalIssueService? `${dashboard.externalIssueService.url}/browse/${issue.externalIssueKey}` : undefined;

    const DetailsCardProps: IPlainCardProps = ({
        onRenderPlainCard: (item) => <TestIssueDisplayNameCard key={`k-${item.issue.key}`} issue={item.issue} statusContext={item.statusContext}/>,
        renderData: {issue: issue, statusContext: statusContext},
        directionalHint: DirectionalHint.rightTopEdge,
        calloutProps: { isBeakVisible: false }
    });

    const textNode = <Text style={{textOverflow: 'ellipsis', overflow: 'hidden', whiteSpace: 'nowrap', cursor: !externalIssueUrl? 'default' : 'pointer'}}>{issue.displayName}</Text>;

    return <HoverCard
                plainCardProps={DetailsCardProps}
                type={HoverCardType.plain} cardOpenDelay={150} sticky={false} styles={{host: {width: '100%'}}}
                >
                <Stack horizontal verticalAlign="center" style={{ padding: 4 }}>
                    {!externalIssueUrl && textNode }
                    {!!externalIssueUrl && <Link href={externalIssueUrl} target="_blank">{textNode}</Link>}
                </Stack>
            </HoverCard>
});

const TestIssueSummary: React.FC<{ issue: TestIssueType, statusContext: TestIssueContext, fingerprints?: string[] }> = observer(({ issue, statusContext, fingerprints }) => {
    const [altMessage, setAltMessage] = useState<string | undefined>();

    useEffect(() => {
        if (statusContext.isKnownIssuesLoaded && (!issue.summary || !!fingerprints )) {
            statusContext.fetchErrorSummary(issue, fingerprints).then((message) => {
                setAltMessage(message);
            });
        }
    }, [statusContext, statusContext.updated, issue, issue.updated, fingerprints?.join()]);

    return <Stack horizontal verticalAlign="start" style={{ cursor: 'default', paddingTop: 4 }}>
                <Text style={{overflow: 'hidden', textOverflow: 'ellipsis', whiteSpace: 'nowrap'}}>{!fingerprints? (issue.summary ?? altMessage) : (altMessage ?? issue.summary)}</Text>
            </Stack>
});

const TestIssueDetails: React.FC<{ container: Flag<TestIssueType>, statusContext: TestIssueContext }> = observer(({ container, statusContext }) => {
    const [outcome, setOutcome] = useState<TestPhaseOutcome | undefined>();

    const issue = container.item;

    useEffect(() => {
        if (statusContext.isKnownIssuesLoaded && !issue.isProxy && issue.summary === undefined) {
            statusContext.fetchErrorSummary(issue).then((message) => {
                if (message) {
                    issue.summary = message;
                    issue.setUpdated();
                }
            });
        }
    }, [statusContext, statusContext.updated, issue]);

    useEffect(() => {
        if (!testIssueHandler.queryPhaseOutcomesLoading) {
            const fingerprints = issue.errorFingerprints;
            const outcomeFound = statusContext.findFromLatestPhaseOutcomes((_, entry) => {
                return !!entry.errorFingerprint && fingerprints.some(f => f === entry.errorFingerprint)
            }, issue.phases?.map(p => p.phaseId) ?? [])?.outcome;
            setOutcome(outcomeFound ?? TestPhaseOutcome.Unknown);
        }
    }, [testIssueHandler.queryPhaseOutcomesLoading, statusContext, issue, issue.updated])

    testIssueHandler.subscribeToQueryPhaseOutcomesLoading();

    return <Stack verticalFill>
            <Stack horizontal verticalAlign="start" verticalFill>
                <Stack horizontal verticalAlign="center" style={{height: 28}}>
                    <Stack style={{ paddingRight: 4, cursor: 'pointer' }} onClick={() => container.toggle()}>
                        <FontIcon style={{ fontSize: 13 }} iconName={container.flag() ? "ChevronDown" : "ChevronRight"} />
                    </Stack>
                    <Stack style={{ paddingRight: 2, cursor: 'default', width: 18 }} title={outcome}>
                        {!outcome && <Spinner size={SpinnerSize.xSmall} />}
                        {!!outcome && <FontIcon style={{ fontSize: 16, color: getPhaseOutcomeColor(outcome) }} iconName={"SquareShapeSolid"} />}
                    </Stack>
                </Stack>
                <Stack onClick={() => container.toggle(true)} style={{ overflow: 'hidden'}} grow verticalFill>
                    <EditableTextField
                        key={`s-${issue.updated}`}
                        text={issue.summary}
                        onChange={(value) => { issue.summary = value; issue.commit(); }}
                        placeholder="add a summary"
                        disableMarkdown={true}
                    />
                </Stack>
            </Stack>
            { container.flag() &&
                <EditableTextField
                    key={`n-${issue.updated}`}
                    label="Notes"
                    text={issue.notes}
                    onChange={(value) => { issue.notes = value; issue.commit(); }}
                    placeholder="add notes"
                    multiline={true}
                />
            }
        </Stack>
});

const TestIssueLinks: React.FC<{ issue: TestIssueType, statusContext: TestIssueContext }> = observer(({ issue, statusContext }) => {
    issue.subscribeUpdated();

    const phaseCount = useMemo(() => {
        const phaseIds = issue.errorFingerprints
            .reduce((set, fingerprint) => statusContext.errorFingerprints.has(fingerprint)? set.union(statusContext.errorFingerprints.get(fingerprint)) : set , new Set<string>());
        
        return phaseIds.values().filter(pid => issue.matchPhase(pid)).toArray().length;
    }, [issue, issue.updated, statusContext]);

    return <Stack style={{ paddingTop: 4 }} tokens={{childrenGap: 5}} horizontal>
                <Link style={{position: 'relative', cursor: 'pointer'}}
                    title="Filter phases"
                    onClick={() => {
                        phaseFiltersContext.setFilteredFingerprints(statusContext.testStatus.test.id, issue.errorFingerprints);
                        statusContext.triggerOnFilterChangeCallback();
                        statusContext.triggerOnDismissCallback();
                    }}
                >
                    <FontIcon
                        iconName="Filter"
                        style={{fontSize: 16, paddingLeft: 6}}
                        />
                    <Text style={{position: "absolute", right: 0, bottom: 0, fontSize: 9}}>{phaseCount}</Text>
                </Link>
            { issue.isProxy && !!issue.id &&
                <Link style={{paddingLeft: 3, paddingTop: 2}} href={`/test-automation/issue/${issue.id}`} target="_blank" title="Open issue history">
                    <FontIcon iconName="TimeEntry" style={{cursor: 'pointer', fontSize: 16}}/>
                </Link>
            }
        </Stack>
});

const onRenderStreamsCard = (props: {streams?: Set<StreamData>, project: string}): JSX.Element => {
    const {streams, project} = props;
    return <Stack style={{pointerEvents: 'none', padding: 10, maxWidth: 600}} tokens={{childrenGap: 5}}>
                {project}: {Array.from(streams?.values().map(s => s.name) ?? []).join(', ')}
            </Stack>
}

const TestIssueStreams: React.FC<{ issue: TestIssueType, statusContext: TestIssueContext }> = observer(({ issue, statusContext }) => {
    const [streams, setStreams] = useState<MapSet<StreamData> | undefined>();

    useEffect(() => {
        if (!testIssueHandler.queryPhaseOutcomesLoading) {
            const fingerprints = issue.errorFingerprints;
            const streamSet = new MapSet<StreamData>();
            statusContext.walkAllLatestPhaseOutcomes((_, entry) => {
                if (!!entry.errorFingerprint
                    && fingerprints.some(f => f === entry.errorFingerprint)) {
                    const streamData = projectStore.streamById(entry.streamId);
                    if (!!streamData) {
                        streamSet.get(streamData.project?.name ?? "").add(streamData);
                    }
                }
            }, issue.phases?.map(p => p.phaseId) ?? []);
            setStreams(streamSet);
        }
    }, [testIssueHandler.queryPhaseOutcomesLoading, statusContext, issue, issue.updated])

    testIssueHandler.subscribeToQueryPhaseOutcomesLoading();
    statusContext.subscribeUpdate();

    const projects = useMemo(() => Array.from(streams?.entries().map(([key, ]) => key) ?? []).sort((a, b) => a.localeCompare(b)), [streams]);

    const DetailsCardProps = (item: {streams?: Set<StreamData>, project: string}): IPlainCardProps => ({
        onRenderPlainCard: onRenderStreamsCard,
        renderData: item,
        directionalHint: DirectionalHint.bottomLeftEdge,
        calloutProps: { isBeakVisible: false }
    });

    return <>
            { !testIssueHandler.queryPhaseOutcomesLoading && projects.map(p =>
                <HoverCard key={`p-${p}`}
                    plainCardProps={DetailsCardProps({streams: streams?.get(p), project: p})}
                    type={HoverCardType.plain} cardOpenDelay={300} sticky={false} styles={{host: {width: '100%'}}}>
                    <Stack style={{paddingTop: 4, paddingBottom: 4}}>
                        <Text style={{textOverflow: 'ellipsis', overflow: 'hidden', whiteSpace: 'nowrap', cursor: 'default'}}>
                            {projects.length > 1 && !!p && `${p}: `}
                            {Array.from(streams?.get(p).values().map(s => s.name) ?? []).join(', ')}
                        </Text>
                    </Stack>
                </HoverCard>
            )}
            { testIssueHandler.queryPhaseOutcomesLoading &&
                <Spinner size={SpinnerSize.xSmall} />
            }
   </>
});

const onRenderMetasCard = (metas: string[]): JSX.Element => {
    return <Stack style={{pointerEvents: 'none', padding: 10, maxWidth: 600}} tokens={{childrenGap: 5}}>
                {metas.join(', ')}
            </Stack>
}

const TestIssuePlatforms: React.FC<{ issue: TestIssueType, statusContext: TestIssueContext }> = observer(({ issue, statusContext }) => {
    const [metas, setMetas] = useState<MetadataRef[] | undefined>();

    useEffect(() => {
        if (!testIssueHandler.queryPhaseOutcomesLoading) {
            const fingerprints = issue.errorFingerprints;
            const metaSet = new Set<MetadataRef>();
            statusContext.walkAllLatestPhaseOutcomes((chain, entry) => {
                    if (!!entry.errorFingerprint
                        && fingerprints.some(f => f === entry.errorFingerprint)) {
                        metaSet.add(chain.meta);
                    }
            }, issue.phases?.map(p => p.phaseId) ?? []);
            setMetas(Array.from(metaSet));
        }
    }, [testIssueHandler.queryPhaseOutcomesLoading, statusContext, issue, issue.updated])

    testIssueHandler.subscribeToQueryPhaseOutcomesLoading();
    statusContext.subscribeUpdate();

    const commonKeys = useMemo(() => MetadataRef.identifyCommonKeys(metas ?? []), [metas]);
    const isSamePlatform = useMemo(() => commonKeys.includes('Platform'), [metas]);
    const platformValues = useMemo(() => Array.from(new Set(metas?.map(m =>  m.getValue('Platform') || m.getValues().at(0)))), [metas]);
    const metaValues = useMemo(() => isSamePlatform? Array.from(new Set(metas?.map(m =>  m.getValuesExcept(commonKeys).at(0) || m.getValues().findLast(() => true)))): platformValues, [metas]);

    const DetailsCardProps: IPlainCardProps = ({
        onRenderPlainCard: onRenderMetasCard,
        renderData: metaValues,
        directionalHint: DirectionalHint.bottomLeftEdge,
        calloutProps: { isBeakVisible: false }
    });

    return <>
                { !testIssueHandler.queryPhaseOutcomesLoading &&
                    <HoverCard
                        plainCardProps={DetailsCardProps}
                        type={HoverCardType.plain} cardOpenDelay={300} sticky={false} styles={{host: {width: '100%'}}}>
                        <Stack style={{paddingTop: 4, paddingBottom: 4}}>
                            <Text style={{textOverflow: 'ellipsis', overflow: 'hidden', whiteSpace: 'nowrap', cursor: 'default'}}>
                                {platformValues.join(', ')}
                            </Text>
                        </Stack>
                    </HoverCard>
                }
                { testIssueHandler.queryPhaseOutcomesLoading &&
                    <Spinner size={SpinnerSize.xSmall} />
                }
            </>
});

const TestIssuePhaseResults: React.FC<{ container: Flag<TestIssueType>, statusContext: TestIssueContext }> = observer(({ container, statusContext }) => {
    const [phaseGroups, setPhaseGroups] = useState<TestPhaseStatus[][] | undefined>();
    const [confirmForkingShown, setConfirmForkingShown] = useState<TestPhaseStatus | undefined>(undefined);

    useEffect(() => {
        let cancelled = false;
        if (!testIssueHandler.queryPhaseOutcomesLoading && container.flag()) {
            statusContext.findAllPhaseStatus(container.item)
                .then((results) => {
                    if (cancelled) return;
                    const byPhaseKey = results.reduce((map, phase) => {
                        const key = phase.key;
                        const list = map.get(key) ?? [];
                        list.push(phase);
                        map.set(key, list);
                        return map;
                    }, new Map<string, TestPhaseStatus[]>());
                    setPhaseGroups(
                        byPhaseKey.entries()
                            .map(([key, list]) => ({key: key, list: list})).toArray()
                            .sort((a, b) => a.key.localeCompare(b.key))
                            .map(i => i.list.sort((a, b) => {
                                const aKey = a.testMetadata?.getValue('Platform') ?? a.testMetadata?.getValues().findLast(() => true) ?? "";
                                const bKey = b.testMetadata?.getValue('Platform') ?? b.testMetadata?.getValues().findLast(() => true) ?? "";
                                return aKey.localeCompare(bKey);
                            }))
                    );
                });
        }
        return () => { cancelled = true; }
    }, [container, container.flag(), statusContext, testIssueHandler.queryPhaseOutcomesLoading]);

    testIssueHandler.subscribeToQueryPhaseOutcomesLoading();

    const onForkingIssue = useCallback(async (phase: TestPhaseStatus) => {

        if (!phase.test || !phase.phaseRef) {
            console.error(`Missing test or phase reference in phase ${phase.key}`);
            return;
        }

        const fingerprint = phase.errorFingerprint!;
        const phaseRef = { testId: phase.test.id, phaseId: phase.phaseRef.id };
        const issue = container.item;

        if (!issue.phases
            || (issue.errorFingerprints.length === 1 && issue.phases.length < 2)) {
            console.error("`Not enough information to differentiate phase results");
            return;
        }

        const phaseSubset = issue.phases!.filter(p => p.phaseId !== phase.phaseRef!.id);
        issue.phases = phaseSubset;
        const newIssue = new TestIssue([fingerprint]);
        newIssue.phases = [phaseRef];
        await statusContext.acknowledgeIssue(newIssue);
        await issue.commit();

    },[container]);

    return <Stack>
                {!!confirmForkingShown &&
                    <ConfirmChangeIssueModal
                        title={`Fork Issue for this phase`}
                        text='Are you sure you want to fork this issue for this phase?'
                        textButton="Fork"
                        onClick={() => {
                            return onForkingIssue(confirmForkingShown).then(() => { setConfirmForkingShown(undefined) });
                        }}
                        onClose={() => setConfirmForkingShown(undefined)}
                    />
                }
                { container.flag() && !phaseGroups &&
                    <Stack style={{padding: 5}} horizontalAlign="start"><Spinner size={SpinnerSize.small} /></Stack>
                }
                { container.flag() && !!phaseGroups && 
                    <Stack
                        style={{ margin: '0px 4px 0px 0px', padding: '8px 4px 4px 4px', border: "1px solid #035da18c", borderLeft: 0 }}
                        tokens={{childrenGap: 5}} className="expanded">
                        {
                            phaseGroups.map((phases, index) => {
                                const firstPhase = phases.at(0);
                                if (!firstPhase) return null;
                                const issue = container.item;
                                const hasMultipleFingerprints = container.item.errorFingerprints.filter(f => phases.some(p => p.errorFingerprint === f)).length > 1;
                                return <PhaseResultDetails
                                            key={`p-${firstPhase.key}`}
                                            issue={issue}
                                            phases={phases}
                                            expanded={!index}
                                            onClick={(phase) => statusContext.openPhaseView(phase)}
                                            onFork={issue.isProxy && (hasMultipleFingerprints || issue.phases!.length > 1)? (phase) => setConfirmForkingShown(phase) : undefined}
                                        />
                            })
                        }
                        {!phaseGroups.length && <Stack horizontalAlign="center" style={{padding: 5}}><Text>no phase result found</Text></Stack>}
                    </Stack>
                }
            </Stack>
});

const PhaseResultDetails: React.FC<{ phases: TestPhaseStatus[], issue: TestIssueType, expanded?: boolean, onClick?: (phase: TestPhaseStatus) => void, onFork?: (phase: TestPhaseStatus) => void }> = ({phases, issue, expanded, onClick, onFork}) => {
    const [eventExpanded, setEventExpanded] = useState<boolean>(!!expanded);
    const [selectedMeta, setSelectedMeta] = useState<TestPhaseStatus>(phases.at(0)!);

    const jobContext : JobContext | undefined = useMemo(() => (
        !!selectedMeta.testSession? {
            job: { id: selectedMeta.testSession.jobId, streamId: selectedMeta.testSession.streamId, change: selectedMeta.testSession.commitOrder },
            step: { id: selectedMeta.testSession.stepId! }
        } : undefined
    ), [selectedMeta]);

    const metas = useMemo(() => phases.map(p => p.testMetadata!), [phases]);
    const commonKeys = useMemo(() => MetadataRef.identifyCommonKeys(phases.map(p => p.testMetadata).filter(m => !!m)), [phases]);
    const isSamePlatform = useMemo(() => !!commonKeys?.includes('Platform'), [commonKeys]);
    const metaValues = useMemo(() => Array.from(new Set(metas.map(m =>  m.getValue('Platform') || m.getValues().at(0)))), [metas]);
    const fingerprints = useMemo(() => Array.from(new Set(phases.map(p => p.errorFingerprint!))), [phases]);

    const customClasses = getCustomClasses();

    return <Stack>
            <Stack
                style={{...issueStyles.phaseTag, cursor: 'pointer'}}
                horizontal horizontalAlign="start" verticalAlign="center" tokens={{childrenGap: 5}}
                onClick={() => setEventExpanded(!eventExpanded)}>
                <Stack style={{ paddingTop: 3, paddingRight: 2 }}>
                    <FontIcon style={{ fontSize: 13 }} iconName={eventExpanded ? "ChevronDown" : "ChevronRight"} />
                </Stack>
                <Stack style={{ paddingTop: 2, paddingRight: 2, position: 'relative' }} title={`${selectedMeta.outcome} [${fingerprints.map(f => `!${f.slice(0, 2)}`).join(', ')}]`} horizontal horizontalAlign="center" verticalAlign="center">
                    <FontIcon style={{ fontSize: 15, color: getPhaseOutcomeColor(selectedMeta.outcome) }} iconName={"SquareShapeSolid"} />
                </Stack>
                <Text
                    style={{maxWidth: 'calc(100vw - 500px)', fontSize: 13, fontWeight: 800, userSelect: 'none', textOverflow: 'ellipsis', overflow: 'hidden', whiteSpace: 'nowrap', direction: 'rtl', textAlign: 'right' }}
                    title={selectedMeta.name}>{selectedMeta.name}</Text>
                {!!metaValues &&
                    <Stack horizontal grow horizontalAlign="end" style={{ overflow: 'hidden' }}><Text
                        style={{ userSelect: 'none', textOverflow: 'ellipsis', overflow: 'hidden', whiteSpace: 'nowrap', maxWidth: 200 }}
                        title={metaValues.join(', ')}>{metaValues.join(', ')}</Text></Stack>
                }
            </Stack>
            {eventExpanded && 
                <Stack style={{maxHeight: 600, paddingTop: 4, paddingBottom: 15, paddingLeft: 10, paddingRight: 10}}>
                    <Stack horizontal tokens={{childrenGap: 6}}>
                        <Stack horizontal tokens={{childrenGap: 8}} verticalFill verticalAlign="center" disableShrink>
                            {!!selectedMeta.testSession &&
                                <Text style={{fontSize: 12, fontWeight: 600}}>
                                    {projectStore.streamById(selectedMeta.testSession!.streamId)?.fullname ?? selectedMeta.testSession!.streamId}
                                </Text>
                            }
                            <ChangeButton job={jobContext?.job} />
                            {!!jobContext &&
                                <CommandBarButton
                                    className={customClasses.actionBar}
                                    styles={{ root: { padding: "2px 6px 2px 6px" } }}
                                    iconProps={{ iconName: "Assign" }}
                                    onClick={() => { open(`/job/${jobContext.job?.id}?step=${jobContext.step?.id}`, "_blank") }}
                                    text="View Job"
                                />
                            }
                            {!!onClick &&
                                <CommandBarButton
                                    className={customClasses.actionBar}
                                    styles={{ root: { padding: "2px 6px 2px 6px" } }}
                                    iconProps={{ iconName: "Timeline" }}
                                    onClick={() => { onClick(selectedMeta) }}
                                    text="History"
                                />
                            }
                            {!!onFork &&
                                <CommandBarButton
                                    className={customClasses.actionBar}
                                    styles={{ root: { padding: "2px 6px 2px 6px" } }}
                                    iconProps={{ iconName: "BranchFork" }}
                                    onClick={() => { onFork(selectedMeta) }}
                                    text={`Fork Issue !${selectedMeta.errorFingerprint!.slice(0, 2)}`}
                                />
                            }
                        </Stack>
                        <Stack horizontal horizontalAlign="end" tokens={{childrenGap: 6}} style={{overflow: 'hidden'}} grow>
                            {phases.slice(0, 8).map(phase => {
                                const isSelected = selectedMeta === phase;
                                const color = isSelected? "#035ca1" : (dashboard.darktheme? "#ffffff4d":"#0000004d")
                                const meta = phase.testMetadata!;
                                const metaValues = meta.getValuesExcept(commonKeys);
                                const metaValue = !isSamePlatform ?
                                        [meta.getValue('Platform'), metaValues.at(-1) !== meta.getValue('Platform')? metaValues.at(-1) : undefined].filter(m => !!m).join(' / ')
                                        : metaValues.at(0) || meta.getValues().at(-1);
                                return <Stack key={`m-${phase.testMetadata!.id}`}
                                        onClick={() => setSelectedMeta(phase)}
                                        title={metaValues.join(' / ')}
                                        styles={{root: { selectors: { ':hover': { filter: 'brightness(1.8)' } } }}}
                                        style={{padding: '2px 10px', backgroundColor: color, borderRadius: '5px 5px 0 0', cursor: 'pointer'}}
                                        ><Text style={{whiteSpace: 'nowrap', color: isSelected? 'white' : undefined}}>{metaValue}</Text></Stack>
                                })}
                            {phases.length > 8 &&
                                <Stack
                                title={`${phases.slice(8).length} more environments`}
                                style={{padding: '2px 10px', backgroundColor: dashboard.darktheme? "#ffffff4d":"#0000004d", borderRadius: '5px 5px 0 0', cursor: 'default'}}>
                                    <Text>...</Text></Stack>}
                        </Stack>
                    </Stack>
                    <PhaseEventsPane phase={selectedMeta} onEventsLoaded={() => { }}/>
                </Stack>
            }
        </Stack>
}

const TestIssueFingerprint: React.FC<{ issue: TestIssueType, statusContext: TestIssueContext, fingerprint: string, onCancel?: (string) => void }> = ({ issue, statusContext, fingerprint, onCancel }) => {
    const countOccurrences = useMemo(() => statusContext.errorFingerprints.has(fingerprint)
        && statusContext.errorFingerprints.get(fingerprint).values()
            .filter(pid => issue.matchPhase(pid)).toArray().length, [statusContext, fingerprint, issue]);

    return <Stack style={{...issueStyles.linkTag}}>
                <HoverCard                                
                    plainCardProps={!!countOccurrences? {
                        onRenderPlainCard: () => <Stack style={{padding: '7px 10px', maxWidth: 500}}>
                                <TestIssueSummary issue={issue} statusContext={statusContext} fingerprints={[fingerprint]}/>
                                <Text style={{paddingLeft: 10}}>Occurring in {statusContext.errorFingerprints.get(fingerprint).size} phase(s)</Text>
                            </Stack>,
                        directionalHint: DirectionalHint.topLeftEdge,
                        calloutProps: { isBeakVisible: false }
                    }: {onRenderPlainCard:() => null}}
                    type={HoverCardType.plain} cardOpenDelay={800} sticky={false} styles={{host: {width: '100%'}}}>
                    <Text style={{cursor: 'default', whiteSpace: 'nowrap'}}>
                        !{fingerprint}
                        { !!countOccurrences &&
                            <Link style={{position: 'relative', cursor: 'pointer'}} title="Filter phases"
                                onClick={() => {
                                    phaseFiltersContext.setFilteredFingerprints(statusContext.testStatus.test.id, [fingerprint]);
                                    statusContext.triggerOnFilterChangeCallback();
                                    statusContext.triggerOnDismissCallback();
                                }}
                            >
                                <FontIcon
                                    iconName="Filter"
                                    style={{fontSize: 15, paddingLeft: 6}}
                                    />
                                <Text style={{position: "absolute", right: 0, bottom: 0, fontSize: 9}}>{countOccurrences}</Text>
                            </Link>
                        }
                        { !countOccurrences &&
                            <FontIcon
                                iconName="SearchIssue"
                                style={{cursor: 'default', color: getStatusColors().get(StatusColor.Warnings), fontSize: 13, paddingLeft: 6}}
                                title="not reproduced in current test"
                                />
                        }
                        { !!onCancel &&
                            <FontIcon
                                iconName="Cancel"
                                style={{cursor: 'pointer', fontSize: 11, paddingLeft: 6}}
                                title="Unlink"
                                onClick={() => { onCancel(fingerprint) }}/>
                        }
                    </Text>
                </HoverCard>
            </Stack>
}

const TestIssueDisplayNameCard: React.FC<{ issue: TestIssueType, statusContext: TestIssueContext }> = ({ issue, statusContext }) => {
    const [externalAssociationShown, setExternalAssociationShown] = useState<boolean>(false);
    const [confirmDisbandShown, setConfirmDisbandShown] = useState<boolean>(false);
    const [confirmUnlinkFingerprint, setConfirmUnlinkFingerprint] = useState<string | undefined>();
    const [confirmRemoveExternalShown, setConfirmRemoveExternalShown] = useState<boolean>(false);

    const statusList: IContextualMenuItem[] = [
        {
            key: 'ack',
            iconProps: { iconName: "IssueNew" },
            text: "Acknowledge",
            onClick: () => { statusContext.acknowledgeIssue(issue as TestIssue) },
            disabled: issue.isProxy
        },
        {
            key: 'disband',
            iconProps: { iconName: "RecycleBin" },
            text: "Disband",
            onClick: () => { setConfirmDisbandShown(true) },
            disabled: !issue.isProxy
        },
    ];

    const statusItems: ICommandBarItemProps[] = [
        {
            key: 'status_items',
            text: "Status",
            iconProps: { iconName: "Pulse" },
            subMenuProps: {
                items: statusList
            }
        }
    ];

    const externalList: IContextualMenuItem[] = [];

    if (dashboard.externalIssueService) {

        if (issue.externalIssueKey) {
            externalList.push({
                key: 'external_issue_view',
                text: `View Issue`,
                iconProps: { iconName: "Share" },
                href: `${dashboard.externalIssueService.url}/browse/${issue.externalIssueKey}`,
                target: "_blank",
                style: { color: "unset" }
            });
            externalList.push({
                key: 'external_issue_remove',
                iconProps: { iconName: "Delete" },
                text: `Remove`,
                onClick: () => { setConfirmRemoveExternalShown(true) }
            })
        }

        externalList.push({
            key: 'external_issue_associate',
            iconProps: { iconName: "Link" },
            text: `Associate Issue`,
            onClick: () => { setExternalAssociationShown(true) }
        })

        // externalList.push({
        //     key: 'external_issue_create',
        //     text: `Create New Issue`,
        //     iconProps: { iconName: "Add" },
        //     onClick: () => {  },
        //     disabled: true
        // });

    };

    const externalItems: ICommandBarItemProps[] = [
        {
            key: 'external_items',
            text: issue.externalIssueKey ? issue.externalIssueKey : dashboard.externalIssueService?.name ?? "???",
            iconProps: { iconName: "Tag" },
            subMenuProps: {
                items: externalList
            }
        }
    ];

    const customClasses = getCustomClasses();

    return <>
            {externalAssociationShown && <AssociateExternalIssueModal issue={issue} statusContext={statusContext} onClose={() => { setExternalAssociationShown(false) }} />}
            {confirmDisbandShown &&
                <ConfirmChangeIssueModal
                    title='Disband Issue'
                    text='Are you sure you want to disband this issue?'
                    textButton="Disband"
                    onClick={() => statusContext.disbandIssue(issue)}
                    onClose={() => setConfirmDisbandShown(false)}
                />
            }
            {confirmRemoveExternalShown &&
                <ConfirmChangeIssueModal
                    title={`Remove ${dashboard.externalIssueService?.name ?? "???"}`}
                    text='Are you sure you want to remove this association?'
                    textButton="Remove"
                    onClick={() => { issue.externalIssueKey = undefined; return issue.commit().then(() => {}); }}
                    onClose={() => setConfirmRemoveExternalShown(false)}
                />
            }
            {!!confirmUnlinkFingerprint &&
                <ConfirmChangeIssueModal
                    title={`Unlink fingerprint !${confirmUnlinkFingerprint}`}
                    text='Are you sure you want to unlink this fingerprint?'
                    textButton="Unlink"
                    onClick={() => {
                        const fingerprint = confirmUnlinkFingerprint
                        issue.errorFingerprints = issue.errorFingerprints.filter(f => f !== fingerprint);
                        return issue.commit().then(() => {
                            if (statusContext.errorFingerprints.has(fingerprint)) {
                                statusContext.updateUnAcknowledgeIssues()
                            }
                        });
                    }}
                    onClose={() => setConfirmUnlinkFingerprint(undefined)}
                />
            }
            <Stack style={{padding: 6, maxWidth: 500}} tokens={{childrenGap: 5}}>
                <Stack grow wrap style={{padding: 4, borderRadius: 4, backgroundColor: sectionTitleBackground()}} horizontal verticalAlign="start" tokens={{childrenGap: 2}}>
                    {
                        issue.errorFingerprints.map(fingerprint =>
                            <TestIssueFingerprint key={`f-${fingerprint}`} issue={issue} statusContext={statusContext}
                                fingerprint={fingerprint}
                                onCancel={issue.errorFingerprints.length > 1? (item) => setConfirmUnlinkFingerprint(item) : undefined}
                            />
                        )
                    }
                </Stack>
                <Stack horizontal tokens={{childrenGap: 4}}>
                    <CommandBar styles={{ root: { height: 32, padding: 0, backgroundColor: "unset" } }}
                        className={customClasses.actionBar}
                        items={statusItems}
                        onReduceData={() => undefined} />
                    {!!externalItems.length &&
                        <CommandBar styles={{ root: { height: 32, padding: 0, backgroundColor: "unset" } }}
                            className={customClasses.actionBar}
                            items={externalItems}
                            onReduceData={() => undefined} />
                    }
                </Stack>
            </Stack>
        </>
}

const ConfirmChangeIssueModal: React.FC<{ title: string, text: string, textButton: string, onClick: () => Promise<void>, onClose: () => void }> = ({ title, text, textButton, onClick, onClose }) => {
    const [state, setState] = useState({ submitting: false });

    return  <Dialog
                hidden={false}
                maxWidth={700}
                dialogContentProps={{
                    type: DialogType.normal,
                    title: title,
                    closeButtonAriaLabel: 'Close',
                    subText: text,
                }}
                modalProps={{ isBlocking: state.submitting }}
                onDismiss={() => onClose()}
            >
                <DialogFooter>
                    <PrimaryButton onClick={() => {
                        setState({submitting: true});
                        onClick().then(() => onClose())
                    }} text={textButton} disabled={state.submitting} />
                    <DefaultButton onClick={() => onClose()} text="Cancel" disabled={state.submitting}/>
                </DialogFooter>
            </Dialog>

}

const AssociateExternalIssueModal: React.FC<{ issue: TestIssueType, statusContext: TestIssueContext, onClose: () => void }> = ({ issue, statusContext, onClose }) => {

    const [state, setState] = useState<{ error?: string, issueKey?: string, submitting?: boolean }>({ issueKey: issue.externalIssueKey });
    const { hordeClasses } = getHordeStyling();

    const externalIssueProvider = dashboard.externalIssueService?.name;

    const headerText = `${externalIssueProvider}: Associate Issue`;

    const close = () => {
        onClose();
    };

    const onSetExternalAssociation = async (remove?: boolean) => {

        state.submitting = true;
        setState({ ...state });

        try {

            let issueKey = state.issueKey?.trim();

            if (state.issueKey && state.issueKey.toLowerCase().startsWith("http")) {
                issueKey = "";
                try {
                const url = new URL(state.issueKey);
                if (url.pathname) {
                    const path = url.pathname.split("/");
                    if (path.length > 1) {
                        issueKey = path[path.length - 1];
                    }
                }
                } catch {
                    issueKey = "";
                }
            }

            // catch invalid issue key, tracking https://jira.it.epicgames.com/browse/UE-153911 for server side validation
            if (issueKey) {
                const issueKeyRegex = /^[A-Z]{2,}-\d+$/;
                if (!issueKey.match(issueKeyRegex)) {
                state.submitting = false;
                state.error = `Please provide a valid ${externalIssueProvider} issue key, for example: UE-12345 or ${dashboard.externalIssueService?.url}/browse/UE-12345`;
                setState({ ...state });
                return;
                }
            }


            if (!remove && !issueKey) {
                state.submitting = false;
                state.error = `Please provide a valid ${externalIssueProvider} issue key, for example: UE-12345 or ${dashboard.externalIssueService?.url}/browse/UE-12345`;
                setState({ ...state });

            } else {

                issue.externalIssueKey = remove ? undefined : issueKey

                state.submitting = false;
                state.error = "";
                setState({ ...state });
                if (issue.isProxy) {
                    await issue.commit();
                } else {
                    await statusContext.acknowledgeIssue(issue as TestIssue);
                }
                close();

            }
        } catch (reason) {

            state.submitting = false;
            state.error = reason as string;
            setState({ ...state });
        }

    }

    const height = state.error ? 250 : 210;

    return <Modal className={hordeClasses.modal} isOpen={true} topOffsetFixed={true} styles={{ main: { padding: 8, width: 540, height: height, minHeight: height, hasBeenOpened: false, top: "24px", position: "absolute" } }} onDismiss={() => { close() }}>
            <Stack horizontal styles={{ root: { padding: 8 } }}>
                <Stack.Item grow={2}>
                    <Text variant="mediumPlus">{headerText}</Text>
                </Stack.Item>
                <Stack.Item grow={0}>
                    <IconButton
                        iconProps={{ iconName: 'Cancel' }}
                        ariaLabel="Close popup modal"
                        onClick={() => { close(); }}
                    />
                </Stack.Item>
            </Stack>

            {!!state.error && <MessageBar
                messageBarType={MessageBarType.error}
                isMultiline={false}> {state.error} </MessageBar>}


            <Stack styles={{ root: { paddingLeft: 8, width: 500, paddingTop: 12 } }}>
                <TextField label={`${externalIssueProvider} Issue Key`} placeholder={`Example: UE-12345 or ${dashboard.externalIssueService?.url}/browse/UE-12345`} autoComplete="off"
                    value={state.issueKey ?? ""}
                    onChange={(ev, newValue) => {
                        ev.preventDefault();
                        setState({ ...state, issueKey: newValue?.trim() ?? "" })
                    }} />
            </Stack>

            <Stack tokens={{ childrenGap: 16 }} styles={{ root: { paddingTop: 24, paddingLeft: 8, paddingBottom: 8 } }}>
                <Stack horizontal>
                    <Stack>
                        {!!issue.externalIssueKey && <DefaultButton text="Remove" disabled={state.submitting} onClick={() => { onSetExternalAssociation(true); }} />}
                    </Stack>
                    <Stack grow />
                    <Stack>
                        <Stack horizontal tokens={{ childrenGap: 12 }} style={{ paddingRight: 24 }}>
                            <PrimaryButton text="Associate" disabled={state.submitting ?? false} onClick={() => { onSetExternalAssociation(); }} />
                            <DefaultButton text="Cancel" disabled={state.submitting} onClick={() => { close(); }} />
                        </Stack>
                    </Stack>
                </Stack>
            </Stack>
        </Modal>
}

const getColumns = (status: TestIssueContext) => {

    const columns: IColumn[] = [
        {
            key: 'status',
            name: 'Status',
            minWidth: 60,
            maxWidth: 60,
            isResizable: false,
            isSorted: false,
            onRender: (container: Flag<TestIssueType>) => <TestIssueStatus issue={container.item}/>
        },
        {
            key: 'issueKey',
            name: 'Issues',
            minWidth: 80,
            maxWidth: 80,
            isResizable: false,
            isSorted: false,
            onRender: (container: Flag<TestIssueType>) => <TestIssueDisplayName issue={container.item} statusContext={status}/>
        },
        {
            key: 'details',
            name: 'Details',
            minWidth: 515,
            isResizable: true,
            isSorted: false,
            onRender: (container: Flag<TestIssueType>) => <TestIssueDetails container={container} statusContext={status}/>
        },
        {
            key: 'links',
            name: '',
            minWidth: 40,
            maxWidth: 40,
            isResizable: false,
            isSorted: false,
            onRender: (container: Flag<TestIssueType>) => <TestIssueLinks issue={container.item} statusContext={status}/>
        },
        {
            key: 'streams',
            name: 'Streams',
            minWidth: 80,
            maxWidth: 100,
            isResizable: false,
            isSorted: false,
            onRender: (container: Flag<TestIssueType>) => <TestIssueStreams issue={container.item} statusContext={status}/>
        },
        {
            key: 'platforms',
            name: 'Platforms',
            minWidth: 80,
            maxWidth: 100,
            isResizable: false,
            isSorted: false,
            onRender: (container: Flag<TestIssueType>) => <TestIssuePlatforms issue={container.item} statusContext={status}/>
        },
    ];

    return columns;
}

export const TestIssuesModal: React.FC<{ handler: TestDataHandler, status: TestMetaStatus, sessionId?: string, onDismiss: () => void, onFilterChange: () => void }> = ({ handler, status, sessionId, onDismiss, onFilterChange }) => {

    let title = status.test.name;

    return <Modal isOpen={true} isBlocking={true} topOffsetFixed={true} styles={{ main: { padding: 8, width: 'calc(100vw - 300px)', hasBeenOpened: false, top: "80px", position: "absolute" } }} onDismiss={() => onDismiss()} >
            <Stack grow>
                <Stack horizontal verticalAlign="center">
                    <Stack><Text style={{ paddingLeft: 8, fontSize: 16, fontWeight: 600 }}>Test Issues - {title}</Text></Stack>
                    <Stack grow />
                    <Stack className="Close">
                        <IconButton
                            iconProps={{ iconName: 'Cancel' }}
                            ariaLabel="Close popup modal"
                            onClick={onDismiss}
                        />
                    </Stack>
                </Stack>
                <Stack tokens={{ childrenGap: 40 }} style={{ padding: 8, overflow: "auto", height: 'calc(100vh - 200px)'} }>
                    <TestIssuesView status={status} sessionId={sessionId} handler={handler} onFilterChange={onFilterChange} onDismiss={onDismiss}/>
                </Stack>
            </Stack>
        </Modal>
}
