<template>
    <div class="text-center" v-if="dataLoading">
        <div class="spinner-border" role="status">
            <span class="visually-hidden">Loading...</span>
        </div>
    </div>

    <div v-else-if="'values' in batteryData">
        <div class="row gy-3 mt-0">
            <div class="tab-content col-sm-12 col-md-12" id="v-pills-tabContent">
                <div class="card">
                    <div
                        class="card-header d-flex justify-content-between align-items-center"
                        :class="{
                            'text-bg-danger': batteryData.data_age >= batteryData.max_age,
                            'text-bg-success': batteryData.data_age < batteryData.max_age,
                        }"
                    >
                        <div class="p-1 flex-grow-1">
                            <div class="d-flex flex-wrap">
                                <div style="padding-right: 2em">
                                    {{ $t('battery.battery') }}: {{ batteryData.manufacturer }}
                                </div>
                                <div style="padding-right: 2em" v-if="'serial' in batteryData">
                                    {{ $t('home.SerialNumber') }}{{ batteryData.serial }}
                                </div>
                                <div style="padding-right: 2em" v-if="'fwversion' in batteryData">
                                    {{ $t('battery.FwVersion') }}: {{ batteryData.fwversion }}
                                </div>
                                <div style="padding-right: 2em" v-if="'hwversion' in batteryData">
                                    {{ $t('battery.HwVersion') }}: {{ batteryData.hwversion }}
                                </div>
                                <DataAgeDisplay :data-age-ms="batteryData.data_age * 1000" />
                            </div>
                        </div>
                        <div class="btn-toolbar p-2" role="toolbar">
                            <div class="btn-group me-2" role="group" v-if="hasBatteryInfoSections">
                                <button
                                    type="button"
                                    class="btn btn-sm btn-info"
                                    @click="onShowBatteryInfo"
                                    v-tooltip
                                    :title="$t('battery.ShowBatteryInfo')"
                                >
                                    <BIconCpu style="font-size: 24px" />
                                </button>
                            </div>
                            <div class="btn-group" role="group">
                                <button
                                    type="button"
                                    class="btn btn-sm btn-secondary"
                                    @click="onShowBatterySettings"
                                    v-tooltip
                                    :title="$t('battery.ShowBatterySettings')"
                                >
                                    <BIconSliders style="font-size: 24px" />
                                </button>
                            </div>
                        </div>
                    </div>

                    <div class="card-body">
                        <div class="row flex-row flex-wrap align-items-start g-3">
                            <div
                                v-for="(values, section) in mainBatterySections"
                                :key="section"
                                class="col order-0"
                            >
                                <BatterySectionCard :section="String(section)" :values="values" />
                            </div>
                            <div class="col order-1" v-show="batteryData.showIssues">
                                <div class="card card-table">
                                    <div :class="{ 'card-header': true, 'border-bottom-0': maxIssueValue === 0 }">
                                        <div class="d-flex flex-row justify-content-between align-items-baseline">
                                            {{ $t('battery.issues') }}
                                            <div v-if="maxIssueValue === 0" class="badge text-bg-success">
                                                {{ $t('battery.noIssues') }}
                                            </div>
                                            <div
                                                v-else-if="maxIssueValue === 1"
                                                class="badge text-bg-warning text-dark"
                                            >
                                                {{ $t('battery.warning') }}
                                            </div>
                                            <div v-else-if="maxIssueValue === 2" class="badge text-bg-danger">
                                                {{ $t('battery.alarm') }}
                                            </div>
                                        </div>
                                    </div>
                                    <div class="card-body" v-if="'issues' in batteryData">
                                        <table class="table table-striped table-hover">
                                            <thead>
                                                <tr>
                                                    <th scope="col">{{ $t('battery.issueName') }}</th>
                                                    <th scope="col">{{ $t('battery.issueType') }}</th>
                                                </tr>
                                            </thead>
                                            <tbody>
                                                <tr v-for="(prop, key) in batteryData.issues" v-bind:key="key">
                                                    <th scope="row">{{ $t('battery.' + key) }}</th>
                                                    <td>
                                                        <span
                                                            class="badge"
                                                            :class="{
                                                                'text-bg-warning text-dark': prop === 1,
                                                                'text-bg-danger': prop === 2,
                                                            }"
                                                        >
                                                            <template v-if="prop === 1">{{
                                                                $t('battery.warning')
                                                            }}</template>
                                                            <template v-else>{{ $t('battery.alarm') }}</template>
                                                        </span>
                                                    </td>
                                                </tr>
                                            </tbody>
                                        </table>
                                    </div>
                                </div>
                            </div>
                        </div>
                    </div>
                </div>
            </div>
        </div>
    </div>

    <ModalDialog modalId="batteryInfoView" :title="$t('battery.BatteryInfo')">
        <div class="row flex-row flex-wrap align-items-start g-3">
            <div v-for="(values, section) in infoBatterySections" :key="section" class="col">
                <BatterySectionCard :section="String(section)" :values="values" />
            </div>
        </div>
    </ModalDialog>

    <ModalDialog modalId="batterySettingsView" :title="$t('battery.CurrentSettings')">
        <BatterySectionCard
            v-if="settingsBatteryValues"
            section="settings"
            :values="settingsBatteryValues"
        />
        <BootstrapAlert v-else :show="true" variant="info">
            {{ $t('battery.NoSettingsValues') }}
        </BootstrapAlert>

        <template #footer>
            <button type="button" class="btn btn-primary" @click="openBatterySettingsAdmin">
                <BIconGear />&nbsp;{{ $t('battery.OpenSettings') }}
            </button>
        </template>
    </ModalDialog>
</template>

<script lang="ts">
import { defineComponent } from 'vue';
import * as bootstrap from 'bootstrap';
import type { Battery } from '@/types/BatteryDataStatus';
import type { ValueObject } from '@/types/LiveDataStatus';
import type { StringValue } from '@/types/StringValue';
import { handleResponse, authHeader, authUrl } from '@/utils/authentication';
import BatterySectionCard from '@/components/BatterySectionCard.vue';
import BootstrapAlert from '@/components/BootstrapAlert.vue';
import DataAgeDisplay from '@/components/DataAgeDisplay.vue';
import ModalDialog from '@/components/ModalDialog.vue';
import WebSocketService from '@/utils/websocketService';
import { BIconCpu, BIconGear, BIconSliders } from 'bootstrap-icons-vue';

type SectionMap = Record<string, Record<string, ValueObject | StringValue>>;

export default defineComponent({
    components: {
        BatterySectionCard,
        BootstrapAlert,
        DataAgeDisplay,
        ModalDialog,
        BIconCpu,
        BIconGear,
        BIconSliders,
    },
    data() {
        return {
            socket: {} as WebSocketService,
            heartInterval: 0,
            dataAgeInterval: 0,
            dataLoading: true,
            batteryData: {} as Battery,
            isFirstFetchAfterConnect: true,

            batteryInfoView: {} as bootstrap.Modal,
            batterySettingsView: {} as bootstrap.Modal,

            alertMessageLimit: '',
            alertTypeLimit: 'info',
            showAlertLimit: false,
            checked: false,
        };
    },
    created() {
        this.getInitialData();
        this.initSocket();
        this.initDataAgeing();
    },
    mounted() {
        this.batteryInfoView = new bootstrap.Modal('#batteryInfoView');
        this.batterySettingsView = new bootstrap.Modal('#batterySettingsView');
    },
    unmounted() {
        this.socket?.close();
        clearInterval(this.dataAgeInterval);
    },
    methods: {
        isInfoSectionKey(key: string): boolean {
            return key === 'panels' || key === 'cells' || key === 'modules' || key.startsWith('_');
        },
        onShowBatteryInfo() {
            this.batteryInfoView.show();
        },
        onShowBatterySettings() {
            this.batterySettingsView.show();
        },
        openBatterySettingsAdmin() {
            this.batterySettingsView.hide();
            this.$router.push('/settings/battery');
        },
        getInitialData() {
            console.log('Get initalData for Battery');
            this.dataLoading = true;

            fetch('/api/batterylivedata/status', { headers: authHeader() })
                .then((response) => handleResponse(response, this.$emitter, this.$router))
                .then((data) => {
                    this.batteryData = data;
                    this.dataLoading = false;
                });
        },
        handleMessage(event: MessageEvent) {
            console.log(event);
            this.batteryData = JSON.parse(event.data);
            this.dataLoading = false;
        },
        initSocket() {
            console.log('Starting connection to Battery WebSocket Server');

            const { protocol, host } = location;
            const authString = authUrl();
            const webSocketUrl = `${protocol === 'https:' ? 'wss' : 'ws'}://${authString}${host}/batterylivedata`;

            this.socket = new WebSocketService(webSocketUrl, {
                onMessage: this.handleMessage,
                onOpen: () => {
                    console.log('Battery WebSocket connected');
                },
                onClose: () => {
                    console.log('Battery WebSocket closed');
                },
            });

            // Listen to window events , When the window closes , Take the initiative to disconnect websocket Connect
            window.onbeforeunload = () => {
                this.socket?.close();
            };

            this.socket?.connect();
        },
        initDataAgeing() {
            this.dataAgeInterval = setInterval(() => {
                if (this.batteryData) {
                    this.batteryData.data_age++;
                }
            }, 1000);
        },
    },
    computed: {
        maxIssueValue() {
            return 'issues' in this.batteryData ? Math.max(...Object.values(this.batteryData.issues)) : 0;
        },
        allSections(): SectionMap {
            return (this.batteryData?.values as unknown as SectionMap) || {};
        },
        mainBatterySections(): SectionMap {
            const result: SectionMap = {};
            for (const [key, val] of Object.entries(this.allSections)) {
                if (key !== 'settings' && !this.isInfoSectionKey(key)) {
                    result[key] = val;
                }
            }
            return result;
        },
        infoBatterySections(): SectionMap {
            const result: SectionMap = {};
            for (const [key, val] of Object.entries(this.allSections)) {
                if (this.isInfoSectionKey(key)) {
                    result[key] = val;
                }
            }
            return result;
        },
        hasBatteryInfoSections(): boolean {
            return Object.keys(this.infoBatterySections).length > 0;
        },
        settingsBatteryValues(): Record<string, ValueObject | StringValue> | null {
            return this.allSections.settings || null;
        },
    },
});
</script>

<style scoped>
.btn-group {
    border-radius: var(--bs-border-radius);
    margin-top: 0.25rem;
}
</style>
