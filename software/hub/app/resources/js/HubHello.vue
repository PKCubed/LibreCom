<script setup>
defineProps({
    greeting: { type: String, required: true },
});
</script>

<template>
    <p class="text-slate-700">{{ greeting }}</p>
</template>
