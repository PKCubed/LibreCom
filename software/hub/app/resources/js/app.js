import { createApp } from 'vue';
import HubHello from './HubHello.vue';

const hubHello = document.querySelector('#hub-hello');

if (hubHello) {
    createApp(HubHello, { greeting: hubHello.dataset.greeting }).mount(hubHello);
}
