<template>
    <div class="card h-100">
        <div class="card-header text-bg-primary d-flex flex-wrap justify-content-between align-items-center gap-2">
            <div class="d-flex align-items-center gap-2">
                <span>{{ $t('history.Title') }}</span>
                <span
                    class="badge text-bg-light text-dark"
                    v-if="spanLabel"
                    v-tooltip
                    :title="$t('history.CapturedTooltip', { mem: historyData.psram ? 'PSRAM' : 'RAM' })"
                >
                    {{ spanLabel }}
                </span>
                <span class="badge text-bg-warning text-dark" v-if="viewEnd !== null || isCustomZoom">
                    {{ windowBadgeLabel }}
                </span>
            </div>
            <div class="d-flex flex-wrap align-items-center gap-1">
                <button
                    v-if="viewEnd !== null || isCustomZoom"
                    type="button"
                    class="btn btn-sm btn-warning fw-semibold"
                    @click="resetToLive"
                >
                    {{ $t('history.Live') }}
                </button>
                <div class="btn-group btn-group-sm" role="group">
                    <button
                        v-for="opt in rangeOptions"
                        :key="opt.sec"
                        type="button"
                        class="btn"
                        :class="selectedRange === opt.sec ? 'btn-light' : 'btn-outline-light'"
                        @click="selectRange(opt.sec)"
                    >
                        {{ opt.label }}
                    </button>
                </div>
                <button
                    type="button"
                    class="btn btn-sm btn-outline-light"
                    @click="fetchHistory"
                    :title="$t('base.Reload')"
                >
                    <BIconArrowClockwise />
                </button>
            </div>
        </div>

        <div class="card-body p-2 d-flex flex-column">
            <!-- Series Toggle Pills -->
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

            <!-- Hover Readout Bar -->
            <div class="small text-muted mb-1 d-flex flex-wrap gap-2 readout-bar">
                <template v-if="hoverPoint">
                    <span class="fw-semibold text-body">{{ formatTime(hoverPoint.t, true) }}</span>
                    <span v-if="visible.pv" style="color: #f59e0b">PV: {{ hoverPoint.pv }} W</span>
                    <span v-if="visible.load" style="color: #3b82f6">{{ $t('history.Load') }}: {{ hoverPoint.load }} W</span>
                    <span v-if="visible.grid" style="color: #ef4444">{{ $t('history.Grid') }}: {{ hoverPoint.grid }} W</span>
                    <span v-if="visible.bat" style="color: #10b981">{{ $t('history.Battery') }}: {{ hoverPoint.bat }} W</span>
                    <span v-if="visible.soc && hoverPoint.soc !== null" style="color: #a855f7">
                        SoC: {{ hoverPoint.soc }} %
                    </span>
                </template>
                <span v-else-if="sampleCount >= 2">{{ $t('history.GestureHint') }}</span>
            </div>

            <div v-if="sampleCount < 2" class="text-center text-muted my-auto py-4">
                {{ $t('history.Collecting') }}
            </div>

            <svg
                v-else
                ref="chartSvg"
                viewBox="0 0 640 220"
                class="history-svg w-100"
                @mousedown="onMouseDown"
                @mousemove="onMouseMove"
                @mouseup="onMouseUp"
                @mouseleave="onMouseLeave"
                @dblclick="onDoubleClick"
                @wheel.prevent="onWheel"
                @touchstart="onTouchStart"
                @touchmove="onTouchMove"
                @touchend="onTouchEnd"
                @touchcancel="onTouchEnd"
            >
                <!-- Horizontal Watt Grid Lines -->
                <g v-for="tick in yTicks" :key="'y-' + tick.val">
                    <line
                        :x1="pad.left"
                        :y1="tick.y"
                        :x2="width - pad.right"
                        :y2="tick.y"
                        :stroke="tick.val === 0 ? 'var(--bs-secondary-color)' : 'var(--bs-border-color)'"
                        :stroke-dasharray="tick.val === 0 ? '4 3' : '2 3'"
                        :stroke-width="tick.val === 0 ? 1.2 : 0.8"
                    />
                    <text :x="pad.left - 6" :y="tick.y + 3" text-anchor="end" class="axis-label">
                        {{ tick.val }}
                    </text>
                </g>

                <!-- Right Y-Axis (SoC %) -->
                <template v-if="visible.soc">
                    <text
                        v-for="pct in [0, 50, 100]"
                        :key="'soc-' + pct"
                        :x="width - pad.right + 6"
                        :y="socToY(pct) + 3"
                        text-anchor="start"
                        class="axis-label"
                        fill="#a855f7"
                    >
                        {{ pct }}%
                    </text>
                </template>

                <!-- X-Axis Time Labels -->
                <g v-for="xt in xTicks" :key="'x-' + xt.idx">
                    <line
                        :x1="xt.x"
                        :y1="pad.top"
                        :x2="xt.x"
                        :y2="height - pad.bottom"
                        stroke="var(--bs-border-color)"
                        stroke-dasharray="2 3"
                        stroke-width="0.7"
                    />
                    <text :x="xt.x" :y="height - 8" text-anchor="middle" class="axis-label">
                        {{ xt.label }}
                    </text>
                </g>

                <!-- Watt Polylines -->
                <path v-if="visible.pv" :d="buildPath('pv')" fill="none" stroke="#f59e0b" stroke-width="2" />
                <path v-if="visible.load" :d="buildPath('load')" fill="none" stroke="#3b82f6" stroke-width="2" />
                <path v-if="visible.grid" :d="buildPath('grid')" fill="none" stroke="#ef4444" stroke-width="1.8" />
                <path v-if="visible.bat" :d="buildPath('bat')" fill="none" stroke="#10b981" stroke-width="2" />

                <!-- SoC Dashed Polyline -->
                <path
                    v-if="visible.soc"
                    :d="buildSocPath()"
                    fill="none"
                    stroke="#a855f7"
                    stroke-width="1.8"
                    stroke-dasharray="5 3"
                />

                <!-- Hover Crosshair -->
                <template v-if="hoverIdx !== null && hoverPoint">
                    <line
                        :x1="idxToX(hoverIdx)"
                        :y1="pad.top"
                        :x2="idxToX(hoverIdx)"
                        :y2="height - pad.bottom"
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
        </div>
    </div>
</template>

<script lang="ts">
import { defineComponent } from 'vue';
import { authHeader, handleResponse } from '@/utils/authentication';
import { BIconArrowClockwise } from 'bootstrap-icons-vue';

interface HistorySeries {
    t: number[];
    pv: number[];
    grid: number[];
    bat: number[];
    load: number[];
    soc: (number | null)[];
}

interface HistoryResponse {
    psram: boolean;
    capacity: number;
    count: number;
    interval_s: number;
    now: number;
    end: number;
    oldest: number;
    newest: number;
    span_s: number;
    series: HistorySeries;
}

type SeriesKey = 'pv' | 'load' | 'grid' | 'bat' | 'soc';

const MIN_RANGE_SEC = 300;
const MAX_RANGE_SEC = 1209600;

export default defineComponent({
    components: {
        BIconArrowClockwise,
    },
    data() {
        return {
            selectedRange: 3600,
            viewEnd: null as number | null,
            rangeOptions: [
                { sec: 900, label: '15m' },
                { sec: 3600, label: '1h' },
                { sec: 21600, label: '6h' },
                { sec: 86400, label: '24h' },
                { sec: 259200, label: '3d' },
                { sec: 604800, label: '7d' },
                { sec: 1209600, label: '14d' },
            ],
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
            historyData: {
                psram: false,
                capacity: 0,
                count: 0,
                interval_s: 5,
                now: 0,
                end: 0,
                oldest: 0,
                newest: 0,
                span_s: 0,
                series: { t: [], pv: [], grid: [], bat: [], load: [], soc: [] },
            } as HistoryResponse,
            refreshTimer: 0,
            hoverIdx: null as number | null,
            width: 640,
            height: 220,
            pad: { left: 46, right: 38, top: 12, bottom: 26 },

            // Gesture & drag state
            panActive: false,
            panStartClientX: 0,
            panStartDist: 0,
            panStartViewEnd: 0,
            panStartRange: 3600,
            mouseDragging: false,
            mouseMoved: false,
            lastTapTime: 0,
            lastTapX: 0,
            lastTapY: 0,
            lastThrottleFetchMs: 0,
            pendingFetchTimer: 0,
        };
    },
    created() {
        this.fetchHistory();
        this.refreshTimer = window.setInterval(() => {
            if (this.viewEnd === null && !this.panActive) {
                this.fetchHistory();
            }
        }, 15000);
    },
    unmounted() {
        clearInterval(this.refreshTimer);
        clearTimeout(this.pendingFetchTimer);
    },
    computed: {
        sampleCount(): number {
            return this.historyData?.series?.t?.length || 0;
        },
        isCustomZoom(): boolean {
            return !this.rangeOptions.some((opt) => opt.sec === this.selectedRange);
        },
        spanLabel(): string {
            const s = this.historyData?.span_s || 0;
            if (s < 60) return '';
            if (s < 3600) return `${Math.round(s / 60)} min`;
            if (s < 86400) return `${(s / 3600).toFixed(1)} h`;
            return `${(s / 86400).toFixed(1)} d`;
        },
        windowBadgeLabel(): string {
            const zoomTxt =
                this.selectedRange < 3600
                    ? `${Math.round(this.selectedRange / 60)}m`
                    : this.selectedRange < 86400
                      ? `${(this.selectedRange / 3600).toFixed(1).replace(/\.0$/, '')}h`
                      : `${(this.selectedRange / 86400).toFixed(1).replace(/\.0$/, '')}d`;
            if (this.viewEnd === null) {
                return zoomTxt;
            }
            return `${zoomTxt} · ${this.formatTime(this.viewEnd, false)}`;
        },
        plotW(): number {
            return this.width - this.pad.left - this.pad.right;
        },
        plotH(): number {
            return this.height - this.pad.top - this.pad.bottom;
        },
        yBounds(): { min: number; max: number } {
            const s = this.historyData.series;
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
            const steps = 4;
            const ticks: { val: number; y: number }[] = [];
            for (let i = 0; i <= steps; i++) {
                const val = Math.round(min + ((max - min) * i) / steps);
                ticks.push({ val, y: this.wToY(val) });
            }
            if (min < 0 && max > 0 && !ticks.some((t) => t.val === 0)) {
                ticks.push({ val: 0, y: this.wToY(0) });
            }
            return ticks;
        },
        xTicks(): { idx: number; x: number; label: string }[] {
            const n = this.sampleCount;
            if (n < 2) return [];
            const count = Math.min(5, n);
            const ticks: { idx: number; x: number; label: string }[] = [];
            for (let i = 0; i < count; i++) {
                const idx = Math.round((i * (n - 1)) / (count - 1));
                ticks.push({
                    idx,
                    x: this.idxToX(idx),
                    label: this.formatTime(this.historyData.series.t[idx] ?? 0, false),
                });
            }
            return ticks;
        },
        hoverPoint(): { t: number; pv: number; grid: number; bat: number; load: number; soc: number | null } | null {
            if (this.hoverIdx === null || this.hoverIdx < 0 || this.hoverIdx >= this.sampleCount) {
                return null;
            }
            const s = this.historyData.series;
            const i = this.hoverIdx;
            return {
                t: s.t[i] ?? 0,
                pv: s.pv[i] ?? 0,
                grid: s.grid[i] ?? 0,
                bat: s.bat[i] ?? 0,
                load: s.load[i] ?? 0,
                soc: s.soc[i] ?? null,
            };
        },
    },
    methods: {
        selectRange(sec: number) {
            this.selectedRange = sec;
            this.hoverIdx = null;
            this.fetchHistory();
        },
        resetToLive() {
            this.viewEnd = null;
            if (this.isCustomZoom) {
                this.selectedRange = 3600;
            }
            this.hoverIdx = null;
            this.fetchHistory();
        },
        fetchHistory() {
            const endParam = this.viewEnd !== null ? `&end=${Math.round(this.viewEnd)}` : '';
            fetch(`/api/history/status?range=${Math.round(this.selectedRange)}&max_points=200${endParam}`, {
                headers: authHeader(),
            })
                .then((response) => handleResponse(response, this.$emitter, this.$router))
                .then((data) => {
                    if (data && data.series) {
                        this.historyData = data;
                    }
                })
                .catch(() => {
                    // ignore transient network errors on background poll
                });
        },
        scheduleThrottledFetch() {
            const nowMs = Date.now();
            const elapsed = nowMs - this.lastThrottleFetchMs;
            if (elapsed >= 180) {
                this.lastThrottleFetchMs = nowMs;
                this.fetchHistory();
                return;
            }
            clearTimeout(this.pendingFetchTimer);
            this.pendingFetchTimer = window.setTimeout(() => {
                this.lastThrottleFetchMs = Date.now();
                this.fetchHistory();
            }, 180 - elapsed);
        },
        clampViewEnd(candidateEnd: number, rangeSec: number): number | null {
            const newest = this.historyData.newest || this.historyData.now || Math.floor(Date.now() / 1000);
            const oldest = this.historyData.oldest || newest;
            const minEnd = Math.min(newest, oldest + Math.min(rangeSec, Math.max(0, newest - oldest)));
            if (candidateEnd >= newest - 5) {
                return null; // Snap cleanly back to Live
            }
            return Math.max(minEnd, Math.round(candidateEnd));
        },
        applyPanDelta(dxPx: number, svgEl: SVGSVGElement | null) {
            if (!svgEl) return;
            const rect = svgEl.getBoundingClientRect();
            const plotWidthPx = (this.plotW / this.width) * rect.width;
            if (plotWidthPx <= 1) return;
            const deltaSec = -(dxPx / plotWidthPx) * this.panStartRange;
            this.viewEnd = this.clampViewEnd(this.panStartViewEnd + deltaSec, this.selectedRange);
            this.scheduleThrottledFetch();
        },
        zoomAtClientX(clientX: number, svgEl: SVGSVGElement | null, zoomFactor: number) {
            if (!svgEl) return;
            const rect = svgEl.getBoundingClientRect();
            const svgX = ((clientX - rect.left) / rect.width) * this.width;
            const rel = Math.max(0, Math.min(1, (svgX - this.pad.left) / this.plotW));

            const curEnd = this.viewEnd ?? (this.historyData.newest || this.historyData.now || Math.floor(Date.now() / 1000));
            const curStart = curEnd - this.selectedRange;
            const anchorTs = curStart + rel * this.selectedRange;

            const newRange = Math.max(MIN_RANGE_SEC, Math.min(MAX_RANGE_SEC, Math.round(this.selectedRange * zoomFactor)));
            const newEnd = anchorTs + (1 - rel) * newRange;

            this.selectedRange = newRange;
            this.viewEnd = this.clampViewEnd(newEnd, newRange);
            this.hoverIdx = null;
            this.fetchHistory();
        },
        idxToX(idx: number): number {
            const n = this.sampleCount;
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
            const arr = this.historyData.series[key];
            if (!arr || arr.length < 2) return '';
            return arr
                .map((v, i) => `${i === 0 ? 'M' : 'L'}${this.idxToX(i).toFixed(1)},${this.wToY(v).toFixed(1)}`)
                .join(' ');
        },
        buildSocPath(): string {
            const arr = this.historyData.series.soc;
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
        formatTime(epochSec: number, withSec: boolean): string {
            if (!epochSec) return '';
            const d = new Date(epochSec * 1000);
            const hh = d.getHours().toString().padStart(2, '0');
            const mm = d.getMinutes().toString().padStart(2, '0');
            const multiDay = this.selectedRange > 86400 || (this.historyData?.span_s || 0) > 86400;
            if (multiDay) {
                const dd = d.getDate().toString().padStart(2, '0');
                const mo = (d.getMonth() + 1).toString().padStart(2, '0');
                return `${dd}.${mo} ${hh}:${mm}`;
            }
            if (!withSec) return `${hh}:${mm}`;
            const ss = d.getSeconds().toString().padStart(2, '0');
            return `${hh}:${mm}:${ss}`;
        },
        updateHoverFromClientX(clientX: number, svg: SVGSVGElement | null) {
            if (!svg || this.sampleCount < 2) return;
            const rect = svg.getBoundingClientRect();
            const svgX = ((clientX - rect.left) / rect.width) * this.width;
            const rel = (svgX - this.pad.left) / this.plotW;
            const idx = Math.round(Math.max(0, Math.min(1, rel)) * (this.sampleCount - 1));
            this.hoverIdx = idx;
        },
        onMouseDown(e: MouseEvent) {
            if (e.button !== 0) return;
            this.mouseDragging = true;
            this.mouseMoved = false;
            this.panStartClientX = e.clientX;
            this.panStartRange = this.selectedRange;
            this.panStartViewEnd =
                this.viewEnd ?? (this.historyData.newest || this.historyData.now || Math.floor(Date.now() / 1000));
        },
        onMouseMove(e: MouseEvent) {
            const svg = e.currentTarget as SVGSVGElement | null;
            if (this.mouseDragging) {
                const dx = e.clientX - this.panStartClientX;
                if (Math.abs(dx) > 4) {
                    this.mouseMoved = true;
                    this.hoverIdx = null;
                    this.applyPanDelta(dx, svg);
                    return;
                }
            }
            this.updateHoverFromClientX(e.clientX, svg);
        },
        onMouseUp() {
            if (this.mouseDragging && this.mouseMoved) {
                this.fetchHistory();
            }
            this.mouseDragging = false;
            this.mouseMoved = false;
        },
        onMouseLeave() {
            if (this.mouseDragging && this.mouseMoved) {
                this.fetchHistory();
            }
            this.mouseDragging = false;
            this.mouseMoved = false;
            this.hoverIdx = null;
        },
        onDoubleClick(e: MouseEvent) {
            this.zoomAtClientX(e.clientX, e.currentTarget as SVGSVGElement | null, 0.5);
        },
        onWheel(e: WheelEvent) {
            const factor = e.deltaY < 0 ? 0.65 : 1.5;
            this.zoomAtClientX(e.clientX, e.currentTarget as SVGSVGElement | null, factor);
        },
        onTouchStart(e: TouchEvent) {
            if (e.touches.length === 2) {
                const t0 = e.touches[0];
                const t1 = e.touches[1];
                if (!t0 || !t1) return;
                this.panActive = true;
                this.hoverIdx = null;
                this.panStartClientX = (t0.clientX + t1.clientX) / 2;
                this.panStartDist = Math.hypot(t1.clientX - t0.clientX, t1.clientY - t0.clientY);
                this.panStartRange = this.selectedRange;
                this.panStartViewEnd =
                    this.viewEnd ?? (this.historyData.newest || this.historyData.now || Math.floor(Date.now() / 1000));
                return;
            }

            if (e.touches.length === 1) {
                const touch = e.touches[0];
                if (!touch) return;
                const nowMs = Date.now();
                const dist = Math.hypot(touch.clientX - this.lastTapX, touch.clientY - this.lastTapY);
                if (nowMs - this.lastTapTime <= 320 && dist < 28) {
                    e.preventDefault();
                    this.lastTapTime = 0;
                    this.zoomAtClientX(touch.clientX, e.currentTarget as SVGSVGElement | null, 0.5);
                } else {
                    this.lastTapTime = nowMs;
                    this.lastTapX = touch.clientX;
                    this.lastTapY = touch.clientY;
                    this.updateHoverFromClientX(touch.clientX, e.currentTarget as SVGSVGElement | null);
                }
            }
        },
        onTouchMove(e: TouchEvent) {
            const svg = e.currentTarget as SVGSVGElement | null;
            if (e.touches.length >= 2) {
                e.preventDefault();
                const t0 = e.touches[0];
                const t1 = e.touches[1];
                if (!t0 || !t1 || !svg) return;

                if (!this.panActive) {
                    this.panActive = true;
                    this.panStartClientX = (t0.clientX + t1.clientX) / 2;
                    this.panStartDist = Math.hypot(t1.clientX - t0.clientX, t1.clientY - t0.clientY);
                    this.panStartRange = this.selectedRange;
                    this.panStartViewEnd =
                        this.viewEnd ??
                        (this.historyData.newest || this.historyData.now || Math.floor(Date.now() / 1000));
                }

                const midX = (t0.clientX + t1.clientX) / 2;
                const dist = Math.hypot(t1.clientX - t0.clientX, t1.clientY - t0.clientY);

                if (this.panStartDist > 20 && Math.abs(dist / this.panStartDist - 1) > 0.12) {
                    const scaled = Math.round(this.panStartRange * (this.panStartDist / Math.max(20, dist)));
                    this.selectedRange = Math.max(MIN_RANGE_SEC, Math.min(MAX_RANGE_SEC, scaled));
                }

                this.applyPanDelta(midX - this.panStartClientX, svg);
                return;
            }

            if (e.touches.length === 1 && !this.panActive) {
                const touch = e.touches[0];
                if (touch) {
                    this.updateHoverFromClientX(touch.clientX, svg);
                }
            }
        },
        onTouchEnd(e: TouchEvent) {
            if (this.panActive && e.touches.length < 2) {
                this.panActive = false;
                this.fetchHistory();
            }
            if (e.touches.length === 0) {
                this.hoverIdx = null;
            }
        },
    },
});
</script>

<style scoped>
.history-svg {
    max-height: 245px;
    user-select: none;
    touch-action: pan-y;
    cursor: grab;
}

.history-svg:active {
    cursor: grabbing;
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
