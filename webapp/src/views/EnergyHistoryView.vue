<template>
    <BasePage :title="$t('historypage.Title')" :isLoading="dataLoading" :isWideScreen="true" @reload="reloadAll">
        <BootstrapAlert v-model="showAlert" dismissible :variant="alertType" :auto-dismiss="5000">
            {{ alertMessage }}
        </BootstrapAlert>

        <!-- Date Selector & Controls -->
        <div class="card mb-3">
            <div class="card-body d-flex flex-wrap justify-content-between align-items-center gap-2">
                <div class="d-flex flex-wrap align-items-center gap-2">
                    <label for="historyDateInput" class="fw-semibold mb-0">{{ $t('historypage.SelectDate') }}:</label>
                    <div class="btn-group btn-group-sm" role="group">
                        <button type="button" class="btn btn-outline-secondary" @click="shiftDate(-1)">
                            <BIconChevronLeft />
                        </button>
                        <input
                            id="historyDateInput"
                            type="date"
                            class="form-control form-control-sm"
                            style="width: auto"
                            v-model="selectedDateStr"
                            @change="onDateChange"
                        />
                        <button
                            type="button"
                            class="btn btn-outline-secondary"
                            :disabled="selectedDateStr >= todayDateStr"
                            @click="shiftDate(1)"
                        >
                            <BIconChevronRight />
                        </button>
                    </div>
                    <button
                        type="button"
                        class="btn btn-sm btn-outline-primary"
                        :disabled="selectedDateStr === todayDateStr"
                        @click="selectToday"
                    >
                        {{ $t('historypage.Today') }}
                    </button>
                </div>

                <div class="d-flex flex-wrap align-items-center gap-2">
                    <select class="form-select form-select-sm" style="width: auto" v-model="selectedMonth">
                        <option value="all">{{ $t('historypage.AllMonths') }}</option>
                        <option v-for="m in availableMonths" :key="m" :value="m">{{ m }}</option>
                    </select>
                    <button type="button" class="btn btn-sm btn-outline-secondary" @click="reloadAll">
                        <BIconArrowClockwise />
                    </button>
                </div>
            </div>
        </div>

        <!-- Selected Date Summary Tiles -->
        <div class="row row-cols-2 row-cols-md-3 row-cols-xl-6 g-3 mb-3">
            <div class="col">
                <CardElement centerContent textVariant="text-bg-primary" :text="$t('historypage.PvEnergy')">
                    <h4 class="mb-0" style="color: #f59e0b">{{ formatWh(selectedRecord.pvWh) }}</h4>
                </CardElement>
            </div>
            <div class="col">
                <CardElement centerContent textVariant="text-bg-primary" :text="$t('historypage.BatCharged')">
                    <h4 class="mb-0" style="color: #10b981">{{ formatWh(selectedRecord.batChargeWh) }}</h4>
                </CardElement>
            </div>
            <div class="col">
                <CardElement centerContent textVariant="text-bg-primary" :text="$t('historypage.BatDischarged')">
                    <h4 class="mb-0" style="color: #f97316">{{ formatWh(selectedRecord.batDischargeWh) }}</h4>
                </CardElement>
            </div>
            <div class="col">
                <CardElement centerContent textVariant="text-bg-primary" :text="$t('historypage.GridImport')">
                    <h4 class="mb-0" style="color: #ef4444">{{ formatWh(selectedRecord.gridImportWh) }}</h4>
                </CardElement>
            </div>
            <div class="col">
                <CardElement centerContent textVariant="text-bg-primary" :text="$t('historypage.GridExport')">
                    <h4 class="mb-0" style="color: #22c55e">{{ formatWh(selectedRecord.gridExportWh) }}</h4>
                </CardElement>
            </div>
            <div class="col">
                <CardElement centerContent textVariant="text-bg-primary" :text="$t('historypage.LoadEnergy')">
                    <h4 class="mb-0" style="color: #3b82f6">{{ formatWh(selectedRecord.loadWh) }}</h4>
                    <div class="small text-muted mt-1">
                        {{ $t('historypage.Autarky') }}: {{ computeAutarky(selectedRecord) }} %
                    </div>
                </CardElement>
            </div>
        </div>

        <!-- Day Power Curve for Selected Date -->
        <CardElement
            :text="$t('historypage.DayCurveTitle', { date: selectedDateStr })"
            textVariant="text-bg-primary"
            class="mb-3"
        >
            <div class="d-flex flex-wrap gap-1 mb-2">
                <button
                    v-for="s in seriesConfig"
                    :key="s.key"
                    type="button"
                    class="btn btn-sm py-0 px-2 border"
                    :class="visible[s.key] ? '' : 'opacity-50'"
                    :style="{
                        borderColor: s.color + ' !important',
                        color: visible[s.key] ? s.color : 'var(--bs-secondary-color)',
                    }"
                    @click="visible[s.key] = !visible[s.key]"
                >
                    <span class="legend-dot" :style="{ backgroundColor: s.color }"></span>
                    {{ $t('history.' + s.i18nKey) }}
                </button>
            </div>

            <div class="small text-muted mb-1 d-flex flex-wrap gap-2 readout-bar">
                <template v-if="hoverPoint">
                    <span class="fw-semibold text-body">{{ formatClock(hoverPoint.t, true) }}</span>
                    <span v-if="visible.pv" style="color: #f59e0b">PV: {{ hoverPoint.pv }} W</span>
                    <span v-if="visible.load" style="color: #3b82f6">{{ $t('history.Load') }}: {{ hoverPoint.load }} W</span>
                    <span v-if="visible.grid" style="color: #ef4444">{{ $t('history.Grid') }}: {{ hoverPoint.grid }} W</span>
                    <span v-if="visible.bat" style="color: #10b981">{{ $t('history.Battery') }}: {{ hoverPoint.bat }} W</span>
                    <span v-if="visible.soc && hoverPoint.soc !== null" style="color: #a855f7">
                        SoC: {{ hoverPoint.soc }} %
                    </span>
                </template>
                <span v-else-if="dayCurve.t.length >= 2">{{ $t('history.HoverHint') }}</span>
            </div>

            <div v-if="dayCurveLoading" class="text-center py-4">
                <div class="spinner-border spinner-border-sm" role="status"></div>
            </div>
            <div v-else-if="dayCurve.t.length < 2" class="text-center text-muted py-4">
                {{ $t('historypage.NoCurveForDate') }}
            </div>
            <svg
                v-else
                viewBox="0 0 800 220"
                class="w-100 curve-svg"
                @mousemove="onCurveMouseMove"
                @mouseleave="hoverIdx = null"
                @touchmove.prevent="onCurveTouchMove"
                @touchend="hoverIdx = null"
            >
                <g v-for="tick in yTicks" :key="'cy-' + tick.val">
                    <line
                        :x1="pad.left"
                        :y1="tick.y"
                        :x2="curveW - pad.right"
                        :y2="tick.y"
                        :stroke="tick.val === 0 ? 'var(--bs-secondary-color)' : 'var(--bs-border-color)'"
                        :stroke-dasharray="tick.val === 0 ? '4 3' : '2 3'"
                        :stroke-width="tick.val === 0 ? 1.2 : 0.8"
                    />
                    <text :x="pad.left - 6" :y="tick.y + 3" text-anchor="end" class="axis-label">{{ tick.val }}</text>
                </g>

                <template v-if="visible.soc">
                    <text
                        v-for="pct in [0, 50, 100]"
                        :key="'csoc-' + pct"
                        :x="curveW - pad.right + 6"
                        :y="socToY(pct) + 3"
                        text-anchor="start"
                        class="axis-label"
                        fill="#a855f7"
                    >
                        {{ pct }}%
                    </text>
                </template>

                <g v-for="xt in xTicks" :key="'cx-' + xt.idx">
                    <line
                        :x1="xt.x"
                        :y1="pad.top"
                        :x2="xt.x"
                        :y2="curveH - pad.bottom"
                        stroke="var(--bs-border-color)"
                        stroke-dasharray="2 3"
                        stroke-width="0.7"
                    />
                    <text :x="xt.x" :y="curveH - 6" text-anchor="middle" class="axis-label">{{ xt.label }}</text>
                </g>

                <path v-if="visible.pv" :d="buildPath('pv')" fill="none" stroke="#f59e0b" stroke-width="2" />
                <path v-if="visible.load" :d="buildPath('load')" fill="none" stroke="#3b82f6" stroke-width="2" />
                <path v-if="visible.grid" :d="buildPath('grid')" fill="none" stroke="#ef4444" stroke-width="1.8" />
                <path v-if="visible.bat" :d="buildPath('bat')" fill="none" stroke="#10b981" stroke-width="2" />
                <path
                    v-if="visible.soc"
                    :d="buildSocPath()"
                    fill="none"
                    stroke="#a855f7"
                    stroke-width="1.8"
                    stroke-dasharray="5 3"
                />

                <template v-if="hoverIdx !== null && hoverPoint">
                    <line
                        :x1="idxToX(hoverIdx)"
                        :y1="pad.top"
                        :x2="idxToX(hoverIdx)"
                        :y2="curveH - pad.bottom"
                        stroke="var(--bs-body-color)"
                        stroke-dasharray="3 3"
                        stroke-width="1"
                    />
                    <circle v-if="visible.pv" :cx="idxToX(hoverIdx)" :cy="wToY(hoverPoint.pv)" r="3.5" fill="#f59e0b" />
                    <circle v-if="visible.load" :cx="idxToX(hoverIdx)" :cy="wToY(hoverPoint.load)" r="3.5" fill="#3b82f6" />
                    <circle v-if="visible.grid" :cx="idxToX(hoverIdx)" :cy="wToY(hoverPoint.grid)" r="3.5" fill="#ef4444" />
                    <circle v-if="visible.bat" :cx="idxToX(hoverIdx)" :cy="wToY(hoverPoint.bat)" r="3.5" fill="#10b981" />
                    <circle
                        v-if="visible.soc && hoverPoint.soc !== null"
                        :cx="idxToX(hoverIdx)"
                        :cy="socToY(hoverPoint.soc)"
                        r="3.5"
                        fill="#a855f7"
                    />
                </template>
            </svg>
        </CardElement>

        <!-- Daily Bar Chart + Table -->
        <CardElement :text="$t('historypage.DailyOverview')" textVariant="text-bg-primary" class="mb-3">
            <div v-if="filteredDays.length === 0" class="text-center text-muted py-4">
                {{ $t('historypage.NoDailyData') }}
            </div>
            <template v-else>
                <!-- Grouped Bar Chart (max last 31 days of filter) -->
                <svg viewBox="0 0 800 180" class="w-100 mb-3 bar-svg">
                    <g v-for="bt in barYTicks" :key="'by-' + bt.val">
                        <line
                            :x1="barPad.left"
                            :y1="bt.y"
                            :x2="800 - barPad.right"
                            :y2="bt.y"
                            stroke="var(--bs-border-color)"
                            stroke-dasharray="2 3"
                            stroke-width="0.8"
                        />
                        <text :x="barPad.left - 6" :y="bt.y + 3" text-anchor="end" class="axis-label">
                            {{ bt.label }}
                        </text>
                    </g>

                    <g
                        v-for="(bar, bi) in barItems"
                        :key="'b-' + bar.rec.date"
                        class="bar-group"
                        @click="selectDateInt(bar.rec.date)"
                    >
                        <rect
                            v-if="bar.rec.date === selectedDateInt"
                            :x="bar.x - 2"
                            :y="barPad.top"
                            :width="bar.groupW + 4"
                            :height="180 - barPad.top - barPad.bottom"
                            rx="3"
                            fill="var(--bs-primary)"
                            opacity="0.14"
                        />
                        <rect :x="bar.x" :y="bar.yPv" :width="bar.bw" :height="bar.hPv" fill="#f59e0b" rx="1" />
                        <rect :x="bar.x + bar.bw" :y="bar.yBatChg" :width="bar.bw" :height="bar.hBatChg" fill="#10b981" rx="1" />
                        <rect :x="bar.x + bar.bw * 2" :y="bar.yBatDis" :width="bar.bw" :height="bar.hBatDis" fill="#f97316" rx="1" />
                        <rect :x="bar.x + bar.bw * 3" :y="bar.yGridIn" :width="bar.bw" :height="bar.hGridIn" fill="#ef4444" rx="1" />
                        <rect :x="bar.x + bar.bw * 4" :y="bar.yLoad" :width="bar.bw" :height="bar.hLoad" fill="#3b82f6" rx="1" />
                        <text
                            v-if="bi % barLabelStep === 0"
                            :x="bar.x + bar.groupW / 2"
                            :y="172"
                            text-anchor="middle"
                            class="axis-label"
                        >
                            {{ bar.shortLabel }}
                        </text>
                    </g>
                </svg>

                <!-- Daily Table -->
                <div class="table-responsive">
                    <table class="table table-striped table-hover align-middle mb-0">
                        <thead>
                            <tr>
                                <th>{{ $t('historypage.Date') }}</th>
                                <th class="text-end">{{ $t('historypage.PvEnergy') }}</th>
                                <th class="text-end">{{ $t('historypage.BatCharged') }}</th>
                                <th class="text-end">{{ $t('historypage.BatDischarged') }}</th>
                                <th class="text-end">{{ $t('historypage.GridImport') }}</th>
                                <th class="text-end">{{ $t('historypage.GridExport') }}</th>
                                <th class="text-end">{{ $t('historypage.LoadEnergy') }}</th>
                                <th class="text-end">{{ $t('historypage.Autarky') }}</th>
                                <th v-if="isLogged" class="text-end"></th>
                            </tr>
                        </thead>
                        <tbody>
                            <tr
                                v-for="rec in filteredDays"
                                :key="rec.date"
                                :class="{ 'table-primary': rec.date === selectedDateInt }"
                                style="cursor: pointer"
                                @click="selectDateInt(rec.date)"
                            >
                                <td>
                                    {{ formatDateInt(rec.date) }}
                                    <span v-if="rec.isToday" class="badge text-bg-info ms-1">{{ $t('historypage.Today') }}</span>
                                </td>
                                <td class="text-end">{{ formatWh(rec.pvWh) }}</td>
                                <td class="text-end">{{ formatWh(rec.batChargeWh) }}</td>
                                <td class="text-end">{{ formatWh(rec.batDischargeWh) }}</td>
                                <td class="text-end">{{ formatWh(rec.gridImportWh) }}</td>
                                <td class="text-end">{{ formatWh(rec.gridExportWh) }}</td>
                                <td class="text-end">{{ formatWh(rec.loadWh) }}</td>
                                <td class="text-end">{{ computeAutarky(rec) }} %</td>
                                <td v-if="isLogged" class="text-end" @click.stop>
                                    <button
                                        type="button"
                                        class="btn btn-sm btn-outline-danger py-0 px-1"
                                        @click="askClear('date', rec.date)"
                                        :title="$t('historypage.DeleteDay')"
                                    >
                                        <BIconTrash />
                                    </button>
                                </td>
                            </tr>
                        </tbody>
                        <tfoot v-if="filteredDays.length > 1">
                            <tr class="fw-bold">
                                <td>{{ $t('historypage.Total') }}</td>
                                <td class="text-end">{{ formatWh(filteredTotals.pvWh) }}</td>
                                <td class="text-end">{{ formatWh(filteredTotals.batChargeWh) }}</td>
                                <td class="text-end">{{ formatWh(filteredTotals.batDischargeWh) }}</td>
                                <td class="text-end">{{ formatWh(filteredTotals.gridImportWh) }}</td>
                                <td class="text-end">{{ formatWh(filteredTotals.gridExportWh) }}</td>
                                <td class="text-end">{{ formatWh(filteredTotals.loadWh) }}</td>
                                <td class="text-end">{{ computeAutarky(filteredTotals) }} %</td>
                                <td v-if="isLogged"></td>
                            </tr>
                        </tfoot>
                    </table>
                </div>
            </template>
        </CardElement>

        <!-- Data Management / Delete Section -->
        <CardElement v-if="isLogged" :text="$t('historypage.ManageData')" textVariant="text-bg-danger">
            <div class="d-flex flex-wrap gap-2">
                <button type="button" class="btn btn-outline-danger" @click="askClear('curve')">
                    <BIconTrash />&nbsp;{{ $t('historypage.ClearCurve') }}
                </button>
                <button type="button" class="btn btn-outline-danger" @click="askClear('daily')">
                    <BIconTrash />&nbsp;{{ $t('historypage.ClearDaily') }}
                </button>
                <button type="button" class="btn btn-danger" @click="askClear('all')">
                    <BIconTrash />&nbsp;{{ $t('historypage.ClearAll') }}
                </button>
            </div>
        </CardElement>
    </BasePage>

    <ModalDialog modalId="confirmClearModal" :title="$t('historypage.ConfirmDeleteTitle')" :small="true">
        <p class="mb-0">{{ confirmDeleteMessage }}</p>
        <template #footer>
            <button type="button" class="btn btn-danger" @click="executeClear">
                <BIconTrash />&nbsp;{{ $t('historypage.ConfirmDeleteBtn') }}
            </button>
        </template>
    </ModalDialog>
</template>

<script lang="ts">
import { defineComponent } from 'vue';
import * as bootstrap from 'bootstrap';
import BasePage from '@/components/BasePage.vue';
import BootstrapAlert from '@/components/BootstrapAlert.vue';
import CardElement from '@/components/CardElement.vue';
import ModalDialog from '@/components/ModalDialog.vue';
import { authHeader, handleResponse, isLoggedIn } from '@/utils/authentication';
import { BIconArrowClockwise, BIconChevronLeft, BIconChevronRight, BIconTrash } from 'bootstrap-icons-vue';

interface DailyRecord {
    date: number;
    pvWh: number;
    gridImportWh: number;
    gridExportWh: number;
    batChargeWh: number;
    batDischargeWh: number;
    loadWh: number;
    sampleSec: number;
    isToday?: boolean;
}

interface DailyResponse {
    today: DailyRecord;
    days: DailyRecord[];
    totals: DailyRecord;
}

interface CurveSeries {
    t: number[];
    pv: number[];
    grid: number[];
    bat: number[];
    load: number[];
    soc: (number | null)[];
}

type SeriesKey = 'pv' | 'load' | 'grid' | 'bat' | 'soc';
type ClearScope = 'all' | 'curve' | 'daily' | 'date';

function getLocalTodayStr(): string {
    const d = new Date();
    const yyyy = d.getFullYear();
    const mm = (d.getMonth() + 1).toString().padStart(2, '0');
    const dd = d.getDate().toString().padStart(2, '0');
    return `${yyyy}-${mm}-${dd}`;
}

function dateStrToInt(str: string): number {
    return parseInt(str.replaceAll('-', ''), 10) || 0;
}

function dateIntToStr(num: number): string {
    const s = num.toString().padStart(8, '0');
    return `${s.slice(0, 4)}-${s.slice(4, 6)}-${s.slice(6, 8)}`;
}

export default defineComponent({
    components: {
        BasePage,
        BootstrapAlert,
        CardElement,
        ModalDialog,
        BIconArrowClockwise,
        BIconChevronLeft,
        BIconChevronRight,
        BIconTrash,
    },
    data() {
        const today = getLocalTodayStr();
        return {
            isLogged: isLoggedIn(),
            dataLoading: true,
            dayCurveLoading: false,
            todayDateStr: today,
            selectedDateStr: today,
            selectedMonth: 'all',
            dailyData: {
                today: {
                    date: dateStrToInt(today),
                    pvWh: 0,
                    gridImportWh: 0,
                    gridExportWh: 0,
                    batChargeWh: 0,
                    batDischargeWh: 0,
                    loadWh: 0,
                    sampleSec: 0,
                },
                days: [],
                totals: {
                    date: 0,
                    pvWh: 0,
                    gridImportWh: 0,
                    gridExportWh: 0,
                    batChargeWh: 0,
                    batDischargeWh: 0,
                    loadWh: 0,
                    sampleSec: 0,
                },
            } as DailyResponse,
            dayCurve: { t: [], pv: [], grid: [], bat: [], load: [], soc: [] } as CurveSeries,
            seriesConfig: [
                { key: 'pv' as SeriesKey, i18nKey: 'Pv', color: '#f59e0b' },
                { key: 'load' as SeriesKey, i18nKey: 'Load', color: '#3b82f6' },
                { key: 'grid' as SeriesKey, i18nKey: 'Grid', color: '#ef4444' },
                { key: 'bat' as SeriesKey, i18nKey: 'Battery', color: '#10b981' },
                { key: 'soc' as SeriesKey, i18nKey: 'Soc', color: '#a855f7' },
            ],
            visible: {
                pv: true,
                load: true,
                grid: true,
                bat: true,
                soc: true,
            } as Record<SeriesKey, boolean>,
            hoverIdx: null as number | null,
            curveW: 800,
            curveH: 220,
            pad: { left: 48, right: 40, top: 12, bottom: 24 },
            barPad: { left: 48, right: 12, top: 10, bottom: 26 },

            confirmClearModal: {} as bootstrap.Modal,
            pendingClearScope: 'all' as ClearScope,
            pendingClearDate: 0,
            alertMessage: '',
            alertType: 'info',
            showAlert: false,
        };
    },
    created() {
        this.$emitter.on('logged-in', () => {
            this.isLogged = isLoggedIn();
        });
        this.$emitter.on('logged-out', () => {
            this.isLogged = isLoggedIn();
        });
        this.reloadAll();
    },
    mounted() {
        this.confirmClearModal = new bootstrap.Modal('#confirmClearModal');
    },
    computed: {
        selectedDateInt(): number {
            return dateStrToInt(this.selectedDateStr);
        },
        selectedRecord(): DailyRecord {
            const found = this.dailyData.days.find((d) => d.date === this.selectedDateInt);
            if (found) return found;
            return {
                date: this.selectedDateInt,
                pvWh: 0,
                gridImportWh: 0,
                gridExportWh: 0,
                batChargeWh: 0,
                batDischargeWh: 0,
                loadWh: 0,
                sampleSec: 0,
            };
        },
        availableMonths(): string[] {
            const set = new Set<string>();
            for (const d of this.dailyData.days) {
                const s = d.date.toString().padStart(8, '0');
                set.add(`${s.slice(0, 4)}-${s.slice(4, 6)}`);
            }
            return Array.from(set).sort().reverse();
        },
        filteredDays(): DailyRecord[] {
            if (this.selectedMonth === 'all') {
                return this.dailyData.days;
            }
            const prefix = this.selectedMonth.replaceAll('-', '');
            return this.dailyData.days.filter((d) => d.date.toString().startsWith(prefix));
        },
        filteredTotals(): DailyRecord {
            const tot: DailyRecord = {
                date: 0,
                pvWh: 0,
                gridImportWh: 0,
                gridExportWh: 0,
                batChargeWh: 0,
                batDischargeWh: 0,
                loadWh: 0,
                sampleSec: 0,
            };
            for (const r of this.filteredDays) {
                tot.pvWh += r.pvWh;
                tot.gridImportWh += r.gridImportWh;
                tot.gridExportWh += r.gridExportWh;
                tot.batChargeWh += r.batChargeWh;
                tot.batDischargeWh += r.batDischargeWh;
                tot.loadWh += r.loadWh;
                tot.sampleSec += r.sampleSec;
            }
            return tot;
        },
        // Curve helpers
        plotW(): number {
            return this.curveW - this.pad.left - this.pad.right;
        },
        plotH(): number {
            return this.curveH - this.pad.top - this.pad.bottom;
        },
        yBounds(): { min: number; max: number } {
            const s = this.dayCurve;
            let minVal = 0;
            let maxVal = 100;
            const keys: ('pv' | 'load' | 'grid' | 'bat')[] = ['pv', 'load', 'grid', 'bat'];
            for (const k of keys) {
                if (!this.visible[k]) continue;
                for (const v of s[k]) {
                    if (v < minVal) minVal = v;
                    if (v > maxVal) maxVal = v;
                }
            }
            const span = Math.max(50, maxVal - minVal);
            const padAmt = Math.ceil(span * 0.1);
            const niceStep = span > 1500 ? 500 : span > 500 ? 100 : 50;
            const niceMax = Math.ceil((maxVal + padAmt) / niceStep) * niceStep;
            const niceMin = minVal < 0 ? Math.floor((minVal - padAmt) / niceStep) * niceStep : 0;
            return { min: niceMin, max: Math.max(niceMin + niceStep, niceMax) };
        },
        yTicks(): { val: number; y: number }[] {
            const { min, max } = this.yBounds;
            const ticks: { val: number; y: number }[] = [];
            for (let i = 0; i <= 4; i++) {
                const val = Math.round(min + ((max - min) * i) / 4);
                ticks.push({ val, y: this.wToY(val) });
            }
            if (min < 0 && max > 0 && !ticks.some((t) => t.val === 0)) {
                ticks.push({ val: 0, y: this.wToY(0) });
            }
            return ticks;
        },
        xTicks(): { idx: number; x: number; label: string }[] {
            const n = this.dayCurve.t.length;
            if (n < 2) return [];
            const count = Math.min(6, n);
            const ticks: { idx: number; x: number; label: string }[] = [];
            for (let i = 0; i < count; i++) {
                const idx = Math.round((i * (n - 1)) / (count - 1));
                ticks.push({ idx, x: this.idxToX(idx), label: this.formatClock(this.dayCurve.t[idx] ?? 0, false) });
            }
            return ticks;
        },
        hoverPoint(): { t: number; pv: number; grid: number; bat: number; load: number; soc: number | null } | null {
            if (this.hoverIdx === null || this.hoverIdx < 0 || this.hoverIdx >= this.dayCurve.t.length) {
                return null;
            }
            const i = this.hoverIdx;
            return {
                t: this.dayCurve.t[i] ?? 0,
                pv: this.dayCurve.pv[i] ?? 0,
                grid: this.dayCurve.grid[i] ?? 0,
                bat: this.dayCurve.bat[i] ?? 0,
                load: this.dayCurve.load[i] ?? 0,
                soc: this.dayCurve.soc[i] ?? null,
            };
        },
        // Bar chart helpers (chronological ascending, max 31 days)
        barDays(): DailyRecord[] {
            return this.filteredDays.slice(0, 31).reverse();
        },
        maxBarWh(): number {
            let maxWh = 1000;
            for (const r of this.barDays) {
                maxWh = Math.max(maxWh, r.pvWh, r.batChargeWh, r.batDischargeWh, r.gridImportWh, r.loadWh);
            }
            const step = maxWh > 10000 ? 5000 : maxWh > 3000 ? 1000 : 500;
            return Math.ceil(maxWh / step) * step;
        },
        barYTicks(): { val: number; y: number; label: string }[] {
            const max = this.maxBarWh;
            const plotH = 180 - this.barPad.top - this.barPad.bottom;
            const out: { val: number; y: number; label: string }[] = [];
            for (let i = 0; i <= 3; i++) {
                const val = (max * i) / 3;
                const y = this.barPad.top + plotH - (i / 3) * plotH;
                const label = val >= 1000 ? `${(val / 1000).toFixed(1)}k` : `${Math.round(val)}`;
                out.push({ val, y, label });
            }
            return out;
        },
        barLabelStep(): number {
            const n = this.barDays.length;
            if (n <= 10) return 1;
            if (n <= 20) return 2;
            return 3;
        },
        barItems() {
            const days = this.barDays;
            const n = days.length;
            if (n === 0) return [];
            const plotW = 800 - this.barPad.left - this.barPad.right;
            const plotH = 180 - this.barPad.top - this.barPad.bottom;
            const baseY = this.barPad.top + plotH;
            const slotW = plotW / n;
            const groupW = Math.min(40, slotW * 0.8);
            const bw = groupW / 5;
            const max = this.maxBarWh;

            const toH = (wh: number) => Math.max(0, (wh / max) * plotH);
            return days.map((rec, idx) => {
                const x = this.barPad.left + idx * slotW + (slotW - groupW) / 2;
                const hPv = toH(rec.pvWh);
                const hBatChg = toH(rec.batChargeWh);
                const hBatDis = toH(rec.batDischargeWh);
                const hGridIn = toH(rec.gridImportWh);
                const hLoad = toH(rec.loadWh);
                const s = rec.date.toString().padStart(8, '0');
                return {
                    rec,
                    x,
                    groupW,
                    bw,
                    shortLabel: `${s.slice(6, 8)}.${s.slice(4, 6)}`,
                    hPv,
                    yPv: baseY - hPv,
                    hBatChg,
                    yBatChg: baseY - hBatChg,
                    hBatDis,
                    yBatDis: baseY - hBatDis,
                    hGridIn,
                    yGridIn: baseY - hGridIn,
                    hLoad,
                    yLoad: baseY - hLoad,
                };
            });
        },
        confirmDeleteMessage(): string {
            if (this.pendingClearScope === 'date') {
                return this.$t('historypage.ConfirmDeleteDay', { date: dateIntToStr(this.pendingClearDate) });
            }
            if (this.pendingClearScope === 'curve') {
                return this.$t('historypage.ConfirmClearCurve');
            }
            if (this.pendingClearScope === 'daily') {
                return this.$t('historypage.ConfirmClearDaily');
            }
            return this.$t('historypage.ConfirmClearAll');
        },
    },
    methods: {
        reloadAll() {
            this.todayDateStr = getLocalTodayStr();
            this.fetchDaily();
            this.fetchDayCurve();
        },
        fetchDaily() {
            this.dataLoading = true;
            fetch('/api/history/daily', { headers: authHeader() })
                .then((response) => handleResponse(response, this.$emitter, this.$router))
                .then((data) => {
                    if (data && Array.isArray(data.days)) {
                        this.dailyData = data;
                    }
                    this.dataLoading = false;
                })
                .catch(() => {
                    this.dataLoading = false;
                });
        },
        fetchDayCurve() {
            const startMs = new Date(`${this.selectedDateStr}T00:00:00`).getTime();
            const endMs = new Date(`${this.selectedDateStr}T23:59:59`).getTime();
            if (Number.isNaN(startMs) || Number.isNaN(endMs)) {
                this.dayCurve = { t: [], pv: [], grid: [], bat: [], load: [], soc: [] };
                return;
            }
            const startSec = Math.floor(startMs / 1000);
            const endSec = Math.floor(endMs / 1000);
            const isToday = this.selectedDateStr === this.todayDateStr;
            const endParam = isToday ? '' : `&end=${endSec}`;

            this.dayCurveLoading = true;
            fetch(`/api/history/status?range=86400&max_points=240${endParam}`, { headers: authHeader() })
                .then((response) => handleResponse(response, this.$emitter, this.$router))
                .then((data) => {
                    const s = data?.series as CurveSeries | undefined;
                    if (!s || !Array.isArray(s.t)) {
                        this.dayCurve = { t: [], pv: [], grid: [], bat: [], load: [], soc: [] };
                        this.dayCurveLoading = false;
                        return;
                    }
                    const out: CurveSeries = { t: [], pv: [], grid: [], bat: [], load: [], soc: [] };
                    for (let i = 0; i < s.t.length; i++) {
                        const t = s.t[i] ?? 0;
                        if (t >= startSec && t <= endSec) {
                            out.t.push(t);
                            out.pv.push(s.pv[i] ?? 0);
                            out.grid.push(s.grid[i] ?? 0);
                            out.bat.push(s.bat[i] ?? 0);
                            out.load.push(s.load[i] ?? 0);
                            out.soc.push(s.soc[i] ?? null);
                        }
                    }
                    this.dayCurve = out;
                    this.hoverIdx = null;
                    this.dayCurveLoading = false;
                })
                .catch(() => {
                    this.dayCurveLoading = false;
                });
        },
        onDateChange() {
            this.fetchDayCurve();
        },
        selectToday() {
            this.todayDateStr = getLocalTodayStr();
            this.selectedDateStr = this.todayDateStr;
            this.fetchDayCurve();
        },
        selectDateInt(dateInt: number) {
            this.selectedDateStr = dateIntToStr(dateInt);
            this.fetchDayCurve();
        },
        shiftDate(deltaDays: number) {
            const d = new Date(`${this.selectedDateStr}T12:00:00`);
            d.setDate(d.getDate() + deltaDays);
            const yyyy = d.getFullYear();
            const mm = (d.getMonth() + 1).toString().padStart(2, '0');
            const dd = d.getDate().toString().padStart(2, '0');
            this.selectedDateStr = `${yyyy}-${mm}-${dd}`;
            this.fetchDayCurve();
        },
        formatDateInt(num: number): string {
            return dateIntToStr(num);
        },
        formatWh(wh: number): string {
            const val = Number.isFinite(wh) ? wh : 0;
            if (Math.abs(val) >= 1000) {
                return (
                    this.$n(val / 1000, 'decimal', {
                        minimumFractionDigits: 2,
                        maximumFractionDigits: 2,
                    }) + ' kWh'
                );
            }
            return (
                this.$n(val, 'decimal', {
                    minimumFractionDigits: 0,
                    maximumFractionDigits: 0,
                }) + ' Wh'
            );
        },
        computeAutarky(rec: DailyRecord): string {
            if (!rec.loadWh || rec.loadWh <= 0) return '100';
            const pct = Math.max(0, Math.min(100, Math.round((1 - rec.gridImportWh / rec.loadWh) * 100)));
            return pct.toString();
        },
        askClear(scope: ClearScope, date = 0) {
            this.pendingClearScope = scope;
            this.pendingClearDate = date;
            this.confirmClearModal.show();
        },
        executeClear() {
            this.confirmClearModal.hide();
            const payload: { scope: ClearScope; date?: number } = { scope: this.pendingClearScope };
            if (this.pendingClearScope === 'date') {
                payload.date = this.pendingClearDate;
            }
            const formData = new FormData();
            formData.append('data', JSON.stringify(payload));

            fetch('/api/history/clear', {
                method: 'POST',
                headers: authHeader(),
                body: formData,
            })
                .then((response) => handleResponse(response, this.$emitter, this.$router))
                .then((response) => {
                    this.alertMessage = this.$t('historypage.DeleteSuccess');
                    this.alertType = response?.type || 'success';
                    this.showAlert = true;
                    this.reloadAll();
                });
        },
        idxToX(idx: number): number {
            const n = this.dayCurve.t.length;
            if (n <= 1) return this.pad.left;
            return this.pad.left + (idx / (n - 1)) * this.plotW;
        },
        wToY(w: number): number {
            const { min, max } = this.yBounds;
            const ratio = (w - min) / (max - min);
            return this.pad.top + this.plotH - ratio * this.plotH;
        },
        socToY(soc: number): number {
            const ratio = Math.max(0, Math.min(100, soc)) / 100;
            return this.pad.top + this.plotH - ratio * this.plotH;
        },
        buildPath(key: 'pv' | 'load' | 'grid' | 'bat'): string {
            const arr = this.dayCurve[key];
            if (!arr || arr.length < 2) return '';
            return arr
                .map((v, i) => `${i === 0 ? 'M' : 'L'}${this.idxToX(i).toFixed(1)},${this.wToY(v).toFixed(1)}`)
                .join(' ');
        },
        buildSocPath(): string {
            const arr = this.dayCurve.soc;
            if (!arr || arr.length < 2) return '';
            let d = '';
            let penDown = false;
            for (let i = 0; i < arr.length; i++) {
                const v = arr[i];
                if (v === null || v === undefined) {
                    penDown = false;
                    continue;
                }
                d += `${penDown ? 'L' : 'M'}${this.idxToX(i).toFixed(1)},${this.socToY(v).toFixed(1)} `;
                penDown = true;
            }
            return d.trim();
        },
        formatClock(epochSec: number, withSec: boolean): string {
            if (!epochSec) return '';
            const d = new Date(epochSec * 1000);
            const hh = d.getHours().toString().padStart(2, '0');
            const mm = d.getMinutes().toString().padStart(2, '0');
            if (!withSec) return `${hh}:${mm}`;
            const ss = d.getSeconds().toString().padStart(2, '0');
            return `${hh}:${mm}:${ss}`;
        },
        updateCurveHover(clientX: number, target: EventTarget | null) {
            const svg = target as SVGSVGElement | null;
            const n = this.dayCurve.t.length;
            if (!svg || n < 2) return;
            const rect = svg.getBoundingClientRect();
            const svgX = ((clientX - rect.left) / rect.width) * this.curveW;
            const rel = (svgX - this.pad.left) / this.plotW;
            this.hoverIdx = Math.round(Math.max(0, Math.min(1, rel)) * (n - 1));
        },
        onCurveMouseMove(e: MouseEvent) {
            this.updateCurveHover(e.clientX, e.currentTarget);
        },
        onCurveTouchMove(e: TouchEvent) {
            const touch = e.touches[0];
            if (touch) {
                this.updateCurveHover(touch.clientX, e.currentTarget);
            }
        },
    },
});
</script>

<style scoped>
.curve-svg {
    max-height: 245px;
    user-select: none;
    touch-action: pan-y;
}

.bar-svg {
    max-height: 200px;
    user-select: none;
}

.bar-group {
    cursor: pointer;
}

.axis-label {
    font-size: 10px;
    fill: var(--bs-secondary-color);
}

.legend-dot {
    display: inline-block;
    width: 8px;
    height: 8px;
    border-radius: 50%;
    margin-right: 4px;
}

.readout-bar {
    min-height: 1.4em;
}
</style>
