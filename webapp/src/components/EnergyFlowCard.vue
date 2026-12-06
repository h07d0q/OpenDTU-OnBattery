<template>
    <div class="card h-100">
        <div class="card-header text-bg-primary d-flex justify-content-between align-items-center">
            <span>{{ $t('energyflow.Title') }}</span>
            <div class="d-flex align-items-center gap-1">
                <span v-if="batCalibrating" class="badge text-bg-warning text-dark">
                    {{ $t('energyflow.Calibrating') }}
                </span>
                <span class="badge text-bg-light text-dark" v-if="batSoc !== null">
                    SoC {{ formatW(batSoc, 0) }} %
                </span>
            </div>
        </div>
        <div class="card-body d-flex align-items-center justify-content-center p-2">
            <svg viewBox="0 0 460 220" class="energy-flow-svg w-100" role="img" :aria-label="$t('energyflow.Title')">
                <!-- Connection Lines -->
                <!-- PV -> Haus -->
                <line x1="230" y1="70" x2="230" y2="134" class="flow-line-bg" />
                <line
                    v-if="pvPower > 1"
                    x1="230"
                    y1="70"
                    x2="230"
                    y2="128"
                    stroke="#f59e0b"
                    stroke-width="3"
                    stroke-linecap="round"
                    class="flow-anim-forward"
                    :style="{ animationDuration: flowDuration(pvPower) }"
                />
                <polygon v-if="pvPower > 1" points="230,134 224,124 236,124" fill="#f59e0b" />

                <!-- Netz <-> Haus -->
                <line x1="114" y1="170" x2="166" y2="170" class="flow-line-bg" />
                <!-- Grid Import (Netz -> Haus) -->
                <template v-if="gridPower > 1">
                    <line
                        x1="114"
                        y1="170"
                        x2="160"
                        y2="170"
                        stroke="#ef4444"
                        stroke-width="3"
                        stroke-linecap="round"
                        class="flow-anim-forward"
                        :style="{ animationDuration: flowDuration(gridPower) }"
                    />
                    <polygon points="166,170 156,164 156,176" fill="#ef4444" />
                </template>
                <!-- Grid Export (Haus -> Netz) -->
                <template v-else-if="gridPower < -1">
                    <line
                        x1="166"
                        y1="170"
                        x2="120"
                        y2="170"
                        stroke="#22c55e"
                        stroke-width="3"
                        stroke-linecap="round"
                        class="flow-anim-forward"
                        :style="{ animationDuration: flowDuration(-gridPower) }"
                    />
                    <polygon points="114,170 124,164 124,176" fill="#22c55e" />
                </template>

                <!-- Haus <-> Speicher -->
                <line x1="294" y1="170" x2="344" y2="170" class="flow-line-bg" />
                <!-- Battery Charge (Haus -> Speicher) -->
                <template v-if="batPower > 1">
                    <line
                        x1="294"
                        y1="170"
                        x2="338"
                        y2="170"
                        stroke="#10b981"
                        stroke-width="3"
                        stroke-linecap="round"
                        class="flow-anim-forward"
                        :style="{ animationDuration: flowDuration(batPower) }"
                    />
                    <polygon points="344,170 334,164 334,176" fill="#10b981" />
                </template>
                <!-- Battery Discharge (Speicher -> Haus) -->
                <template v-else-if="batPower < -1">
                    <line
                        x1="344"
                        y1="170"
                        x2="300"
                        y2="170"
                        stroke="#f97316"
                        stroke-width="3"
                        stroke-linecap="round"
                        class="flow-anim-forward"
                        :style="{ animationDuration: flowDuration(-batPower) }"
                    />
                    <polygon points="294,170 304,164 304,176" fill="#f97316" />
                </template>

                <!-- Node: PV / Solar (Top) -->
                <g transform="translate(166, 8)">
                    <rect
                        width="128"
                        height="62"
                        rx="10"
                        class="flow-node"
                        :stroke="pvPower > 1 ? '#f59e0b' : 'var(--bs-border-color)'"
                        :stroke-width="pvPower > 1 ? 2 : 1.5"
                    />
                    <circle cx="24" cy="24" r="7" fill="#f59e0b" />
                    <g stroke="#f59e0b" stroke-width="2" stroke-linecap="round">
                        <line x1="24" y1="11" x2="24" y2="14" />
                        <line x1="24" y1="34" x2="24" y2="37" />
                        <line x1="11" y1="24" x2="14" y2="24" />
                        <line x1="34" y1="24" x2="37" y2="24" />
                        <line x1="15" y1="15" x2="17" y2="17" />
                        <line x1="31" y1="31" x2="33" y2="33" />
                        <line x1="33" y1="15" x2="31" y2="17" />
                        <line x1="17" y1="31" x2="15" y2="33" />
                    </g>
                    <text x="44" y="24" class="node-title">{{ $t('energyflow.Pv') }}</text>
                    <text x="44" y="47" class="node-value" fill="#f59e0b">{{ formatW(pvPower) }} W</text>
                </g>

                <!-- Node: Netz (Left) -->
                <g transform="translate(8, 134)">
                    <rect
                        width="106"
                        height="72"
                        rx="10"
                        class="flow-node"
                        :stroke="gridStroke"
                        :stroke-width="Math.abs(gridPower) > 1 ? 2 : 1.5"
                    />
                    <g :stroke="gridColor" stroke-width="1.8" fill="none" stroke-linecap="round" stroke-linejoin="round">
                        <path d="M22 14 L15 38 M22 14 L29 38 M13 21 L31 21 M15 28 L29 28 M17 34 L27 34" />
                    </g>
                    <text x="40" y="23" class="node-title">{{ $t('energyflow.Grid') }}</text>
                    <text x="40" y="43" class="node-value" :fill="gridColor">{{ formatW(Math.abs(gridPower)) }} W</text>
                    <text x="53" y="61" text-anchor="middle" class="node-sub">{{ gridStateLabel }}</text>
                </g>

                <!-- Node: Haus (Center) -->
                <g transform="translate(166, 134)">
                    <rect width="128" height="72" rx="10" class="flow-node" stroke="#3b82f6" stroke-width="2" />
                    <path
                        d="M14 25 L26 14 L38 25 L38 38 L30 38 L30 29 L22 29 L22 38 L14 38 Z"
                        fill="none"
                        stroke="#3b82f6"
                        stroke-width="2"
                        stroke-linejoin="round"
                    />
                    <text x="46" y="23" class="node-title">{{ $t('energyflow.Home') }}</text>
                    <text x="46" y="45" class="node-value" fill="#3b82f6">{{ formatW(loadPower) }} W</text>
                    <text x="64" y="61" text-anchor="middle" class="node-sub">{{ $t('energyflow.Consumption') }}</text>
                </g>

                <!-- Node: Speicher (Right) -->
                <g transform="translate(344, 134)">
                    <rect
                        width="108"
                        height="72"
                        rx="10"
                        class="flow-node"
                        :stroke="batStroke"
                        :stroke-width="batCalibrating || Math.abs(batPower) > 1 ? 2 : 1.5"
                    />
                    <rect x="12" y="15" width="16" height="24" rx="2.5" fill="none" :stroke="batColor" stroke-width="1.8" />
                    <rect x="17" y="12" width="6" height="3" rx="1" :fill="batColor" />
                    <rect
                        x="14"
                        :y="17 + (20 - batFillHeight)"
                        width="12"
                        :height="batFillHeight"
                        rx="1.2"
                        :fill="batColor"
                        opacity="0.85"
                    />
                    <text x="35" y="23" class="node-title">{{ $t('energyflow.Battery') }}</text>
                    <text x="35" y="43" class="node-value" :fill="batColor">{{ formatW(Math.abs(batPower)) }} W</text>
                    <text
                        x="54"
                        y="61"
                        text-anchor="middle"
                        class="node-sub"
                        :fill="batCalibrating ? '#eab308' : 'var(--bs-secondary-color)'"
                        :font-weight="batCalibrating ? '700' : '400'"
                    >
                        {{ batBottomLabel }}
                    </text>
                </g>

                <!-- Flow Badges on Lines -->
                <g transform="translate(230, 102)" v-if="pvPower > 1">
                    <rect x="-24" y="-10" width="48" height="20" rx="10" class="flow-pill" stroke="#f59e0b" />
                    <text x="0" y="4" text-anchor="middle" class="pill-text">{{ formatW(pvPower) }} W</text>
                </g>
                <g transform="translate(140, 148)" v-if="Math.abs(gridPower) > 1">
                    <rect
                        x="-22"
                        y="-9"
                        width="44"
                        height="18"
                        rx="9"
                        class="flow-pill"
                        :stroke="gridPower > 0 ? '#ef4444' : '#22c55e'"
                    />
                    <text x="0" y="4" text-anchor="middle" class="pill-text">{{ formatW(Math.abs(gridPower)) }} W</text>
                </g>
                <g transform="translate(319, 148)" v-if="Math.abs(batPower) > 1">
                    <rect
                        x="-22"
                        y="-9"
                        width="44"
                        height="18"
                        rx="9"
                        class="flow-pill"
                        :stroke="batPower > 0 ? '#10b981' : '#f97316'"
                    />
                    <text x="0" y="4" text-anchor="middle" class="pill-text">{{ formatW(Math.abs(batPower)) }} W</text>
                </g>
            </svg>
        </div>
    </div>
</template>

<script lang="ts">
import { defineComponent, type PropType } from 'vue';
import type { Battery, PowerMeter, SolarCharger, Total } from '@/types/LiveDataStatus';

export default defineComponent({
    props: {
        totalData: { type: Object as PropType<Total>, required: true },
        hasInverters: { type: Boolean, required: true },
        solarChargerData: { type: Object as PropType<SolarCharger>, required: true },
        totalBattData: { type: Object as PropType<Battery>, required: true },
        powerMeterData: { type: Object as PropType<PowerMeter>, required: true },
    },
    computed: {
        pvPower(): number {
            const inv = this.hasInverters ? (this.totalData?.Power?.v ?? 0) : 0;
            const sc = this.solarChargerData?.enabled ? (this.solarChargerData?.power?.v ?? 0) : 0;
            return Math.max(0, inv + sc);
        },
        gridPower(): number {
            return this.powerMeterData?.enabled ? (this.powerMeterData?.Power?.v ?? 0) : 0;
        },
        batPower(): number {
            return this.totalBattData?.enabled ? (this.totalBattData?.power?.v ?? 0) : 0;
        },
        batSoc(): number | null {
            if (!this.totalBattData?.enabled || this.totalBattData?.soc === undefined) {
                return null;
            }
            return Math.max(0, Math.min(100, this.totalBattData.soc.v));
        },
        batCalibrating(): boolean {
            return Boolean(this.totalBattData?.enabled && this.totalBattData?.calibrating === true);
        },
        batFillHeight(): number {
            const pct = this.batSoc ?? 0;
            return Math.max(1, (pct / 100) * 20);
        },
        loadPower(): number {
            if (this.powerMeterData?.enabled && this.powerMeterData?.Consumption !== undefined) {
                return Math.max(0, this.powerMeterData.Consumption.v);
            }
            return Math.max(0, this.pvPower + this.gridPower - this.batPower);
        },
        gridColor(): string {
            if (this.gridPower > 1) return '#ef4444';
            if (this.gridPower < -1) return '#22c55e';
            return 'var(--bs-secondary-color)';
        },
        gridStroke(): string {
            if (this.gridPower > 1) return '#ef4444';
            if (this.gridPower < -1) return '#22c55e';
            return 'var(--bs-border-color)';
        },
        gridStateLabel(): string {
            if (this.gridPower > 1) return this.$t('energyflow.Import');
            if (this.gridPower < -1) return this.$t('energyflow.Export');
            return this.$t('energyflow.Balanced');
        },
        batColor(): string {
            if (this.batCalibrating) return '#eab308';
            if (this.batPower > 1) return '#10b981';
            if (this.batPower < -1) return '#f97316';
            return 'var(--bs-secondary-color)';
        },
        batStroke(): string {
            if (this.batCalibrating) return '#eab308';
            if (this.batPower > 1) return '#10b981';
            if (this.batPower < -1) return '#f97316';
            return 'var(--bs-border-color)';
        },
        batStateLabel(): string {
            if (this.batCalibrating) return this.$t('energyflow.CalibratingShort');
            if (this.batPower > 1) return this.$t('energyflow.Charging');
            if (this.batPower < -1) return this.$t('energyflow.Discharging');
            return this.$t('energyflow.Standby');
        },
        batBottomLabel(): string {
            if (this.batSoc === null) {
                return this.batStateLabel;
            }
            return `${this.batStateLabel} · ${this.formatW(this.batSoc, 0)} %`;
        },
    },
    methods: {
        formatW(val: number, digits = 0): string {
            return this.$n(val, 'decimal', {
                minimumFractionDigits: digits,
                maximumFractionDigits: digits,
            });
        },
        flowDuration(watts: number): string {
            const w = Math.max(10, Math.abs(watts));
            const sec = Math.max(0.45, Math.min(2.0, 2.2 - Math.log10(w) * 0.45));
            return `${sec.toFixed(2)}s`;
        },
    },
});
</script>

<style scoped>
.energy-flow-svg {
    max-height: 250px;
    user-select: none;
}

.flow-node {
    fill: var(--bs-tertiary-bg);
}

.flow-line-bg {
    stroke: var(--bs-border-color);
    stroke-width: 2;
    stroke-dasharray: 4 4;
}

.flow-anim-forward {
    stroke-dasharray: 6 8;
    animation: energyFlowMove linear infinite;
}

@keyframes energyFlowMove {
    from {
        stroke-dashoffset: 28;
    }
    to {
        stroke-dashoffset: 0;
    }
}

.node-title {
    font-size: 11px;
    font-weight: 600;
    fill: var(--bs-secondary-color);
}

.node-value {
    font-size: 15px;
    font-weight: 700;
}

.node-sub {
    font-size: 10px;
    fill: var(--bs-secondary-color);
}

.flow-pill {
    fill: var(--bs-body-bg);
    stroke-width: 1.5;
}

.pill-text {
    font-size: 10px;
    font-weight: 700;
    fill: var(--bs-body-color);
}
</style>
