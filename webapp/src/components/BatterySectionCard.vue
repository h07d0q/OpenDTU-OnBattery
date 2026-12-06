<template>
    <div class="card card-table border-info">
        <div class="card-header text-bg-info">
            <template v-if="section.startsWith('_')">
                {{ section.substring(1) }}
            </template>
            <template v-else>
                {{ $t('battery.' + section) }}
            </template>
        </div>
        <div class="card-body">
            <div class="table-responsive">
                <table class="table table-striped table-hover">
                    <thead>
                        <tr>
                            <th scope="col">{{ $t('battery.Property') }}</th>
                            <th class="value" scope="col">{{ $t('battery.Value') }}</th>
                            <th scope="col">{{ $t('battery.Unit') }}</th>
                        </tr>
                    </thead>
                    <tbody>
                        <tr v-for="(prop, key) in values" :key="key">
                            <th scope="row">{{ $t('battery.' + key) }}</th>
                            <td class="value">
                                <template v-if="isStringValue(prop) && prop.translate">
                                    {{ $t('battery.' + prop.value) }}
                                </template>
                                <template v-else-if="isStringValue(prop)">
                                    {{ prop.value }}
                                </template>
                                <template v-else>
                                    {{
                                        $n(prop.v, 'decimal', {
                                            minimumFractionDigits: prop.d,
                                            maximumFractionDigits: prop.d,
                                        })
                                    }}
                                </template>
                            </td>
                            <td>
                                <template v-if="!isStringValue(prop)">
                                    {{ prop.u }}
                                </template>
                            </td>
                        </tr>
                    </tbody>
                </table>
            </div>
        </div>
    </div>
</template>

<script lang="ts">
import { defineComponent, type PropType } from 'vue';
import type { ValueObject } from '@/types/LiveDataStatus';
import { isStringValue, type StringValue } from '@/types/StringValue';

export default defineComponent({
    props: {
        section: { type: String, required: true },
        values: {
            type: Object as PropType<Record<string, ValueObject | StringValue>>,
            required: true,
        },
    },
    methods: {
        isStringValue,
    },
});
</script>
