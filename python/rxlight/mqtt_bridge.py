"""MQTT bridge with Home Assistant discovery.

Each light in the state file shows up in Home Assistant as a `light` entity
(JSON schema, brightness + colour temperature). The lights never report back,
so the bridge keeps its own state and publishes it (retained).

Env / args:
  MQTT_HOST, MQTT_PORT, MQTT_USER, MQTT_PASS, RX_STATE, RX_BACKEND, RX_HCI,
  RX_CCT_WARM_IS_0 (1 = value 0 means warm; flip if the slider is reversed)
"""
import json
import os
import threading

import paho.mqtt.client as mqtt

from .advertiser import make_advertiser
from .commands import Controller, State

DISC = 'homeassistant'
BASE = 'rxlight'
MIN_K, MAX_K = 2700, 6500


def kelvin_to_value(k: int, warm_is_0: bool) -> int:
    k = max(MIN_K, min(MAX_K, k))
    v = round((k - MIN_K) * 1000 / (MAX_K - MIN_K))
    return v if warm_is_0 else 1000 - v


def ha_to_dev_brightness(b: int) -> int:
    # HA brightness 0..255 -> app scale 0..1000 (the app sends 1 for its minimum)
    return max(1, round(b * 1000 / 255))


class Bridge:
    def __init__(self):
        self.st = State(os.environ.get('RX_STATE', '/data/rxlight.json'))
        self.ctl = Controller(self.st, make_advertiser(os.environ.get('RX_BACKEND', 'hci'),
                                                       int(os.environ.get('RX_HCI', '0'))))
        self.warm_is_0 = os.environ.get('RX_CCT_WARM_IS_0', '1') == '1'
        self.cur = {}  # name -> {"state","brightness","color_temp"}
        self.c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id='rxlight-bridge')
        if os.environ.get('MQTT_USER'):
            self.c.username_pw_set(os.environ['MQTT_USER'], os.environ.get('MQTT_PASS'))
        self.c.will_set(f'{BASE}/status', 'offline', retain=True)
        self.c.on_connect = self.on_connect
        self.c.on_message = self.on_message
        self.work = threading.Lock()

    def on_connect(self, c, userdata, flags, rc, props=None):
        c.publish(f'{BASE}/status', 'online', retain=True)
        for name, light in self.st.data['lights'].items():
            uid = f"rxlight_{self.st.data['addr']}_{light['dev_id']}"
            cfg = {
                'name': None, 'unique_id': uid, 'schema': 'json',
                'device': {'identifiers': [uid], 'name': name, 'manufacturer': 'RX (BLE adv)'},
                'command_topic': f'{BASE}/{name}/set', 'state_topic': f'{BASE}/{name}/state',
                'availability_topic': f'{BASE}/status',
                'brightness': True, 'supported_color_modes': ['color_temp'],
                'color_temp_kelvin': True, 'min_kelvin': MIN_K, 'max_kelvin': MAX_K,
            }
            c.publish(f'{DISC}/light/{uid}/config', json.dumps(cfg), retain=True)
            c.subscribe(f'{BASE}/{name}/set')
            self.cur.setdefault(name, {'state': 'OFF', 'brightness': 255,
                                       'color_temp': 4000, 'color_mode': 'color_temp'})
            self.publish_state(name)

    def publish_state(self, name):
        self.c.publish(f'{BASE}/{name}/state', json.dumps(self.cur[name]), retain=True)

    def on_message(self, c, userdata, msg):
        name = msg.topic.split('/')[1]
        light = self.st.data['lights'].get(name)
        if not light:
            return
        try:
            cmd = json.loads(msg.payload)
        except ValueError:
            return
        threading.Thread(target=self.apply, args=(name, light['dev_id'], cmd), daemon=True).start()

    def apply(self, name, dev, cmd):
        with self.work:
            cur = self.cur[name]
            if cmd.get('state') == 'OFF':
                self.ctl.off(dev); cur['state'] = 'OFF'
            else:
                if cur['state'] != 'ON' or set(cmd) == {'state'}:
                    self.ctl.on(dev); cur['state'] = 'ON'
                if 'brightness' in cmd:
                    self.ctl.brightness(dev, ha_to_dev_brightness(cmd['brightness']))
                    cur['brightness'] = cmd['brightness']
                if 'color_temp' in cmd:
                    self.ctl.cct(dev, kelvin_to_value(cmd['color_temp'], self.warm_is_0))
                    cur['color_temp'] = cmd['color_temp']
            self.publish_state(name)

    def run(self):
        self.c.connect(os.environ.get('MQTT_HOST', 'localhost'), int(os.environ.get('MQTT_PORT', '1883')))
        self.c.loop_forever()


if __name__ == '__main__':
    Bridge().run()
